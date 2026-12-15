use std::collections::{BTreeMap, HashMap};
use std::thread::sleep;
use std::time::Duration;

use serde::Serialize;

use crate::caps::{self, Capabilities};
use crate::features::{self, Feature, Kind, ProductLine, Table};
use crate::{Ddc, Edid, Result, Vcp};

/// A monitor's current value for one feature, ready to show.
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct Reading {
    pub current: u16,
    pub max: u16,
    pub text: String,
    /// Locked in the current mode (ASUS firmware answers 254), or nothing to adjust.
    pub unavailable: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub on: Option<bool>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub selected: Option<String>,
}

/// A feature the monitor doesn't expose, and why (for the dev "unsupported" list).
#[derive(Debug, Clone, Serialize)]
pub struct Support {
    #[serde(flatten)]
    pub feature: Feature,
    pub reason: String,
}

pub struct Monitor {
    /// `/dev/i2c-N` on Linux, `\\.\DISPLAY1` on Windows.
    pub id: String,
    pub connector: Option<String>,
    pub model: String,
    pub edid: Option<Edid>,
    ddc: Box<dyn Ddc>,
    caps: Option<Result<Capabilities>>,
    use_cache: bool,
    /// The 0xEF reply: read once, used for both the table version and the ASUS vendor check.
    version: Option<Option<Vcp>>,
}

impl Monitor {
    pub(crate) fn new(
        ddc: Box<dyn Ddc>,
        id: String,
        connector: Option<String>,
        edid: Option<Edid>,
        os_name: Option<String>,
    ) -> Monitor {
        let model = edid.as_ref().and_then(|e| e.name.clone()).or(os_name).unwrap_or_else(|| "unknown".into());
        Monitor { id, connector, model, edid, ddc, caps: None, use_cache: false, version: None }
    }

    pub(crate) fn set_use_cache(&mut self, use_cache: bool) {
        self.use_cache = use_cache;
    }

    pub fn is_asus(&self) -> bool {
        self.edid.as_ref().is_some_and(|e| e.manufacturer == "AUS")
            || ProductLine::from_model(&self.model) != ProductLine::Unknown
    }

    pub fn product_line(&self) -> ProductLine {
        ProductLine::from_model(&self.model)
    }

    pub fn is_oled(&self) -> bool {
        features::is_oled(&self.model)
    }

    /// Read once per `Monitor`; cached on disk across runs unless disabled, invalidated when FW changes.
    /// Falls back to the strings DisplayWidget Center ships for monitors that don't answer.
    pub fn capabilities(&mut self) -> Result<&Capabilities> {
        if self.caps.is_none() {
            let live_fw = self.use_cache.then(|| self.ddc.get(features::FIRMWARE).ok().map(|v| v.max)).flatten();
            let key = self
                .use_cache
                .then(|| caps::cache_key(&self.model, self.edid.as_ref().and_then(|e| e.serial.as_deref())))
                .flatten();
            let loaded = if let Some(cached) = key.as_deref().and_then(|k| caps::load_cached_with_fw(k, live_fw)) {
                Ok(Capabilities::parse(&cached))
            } else {
                let raw = match self.ddc.capabilities() {
                    Ok(raw) => {
                        if let Some(k) = &key {
                            caps::save_cached_with_fw(k, &raw, live_fw);
                        }
                        Ok(raw)
                    }
                    Err(e) => caps::fallback(&self.model).map(str::to_string).ok_or(e),
                };
                raw.map(|raw| Capabilities::parse(&raw))
            };
            self.caps = Some(loaded);
        }
        self.caps.as_ref().expect("populated above").as_ref().map_err(Clone::clone)
    }

    pub fn is_dock(&self) -> bool {
        features::is_dock(&self.model)
    }

    pub fn is_self_calibration(&self) -> bool {
        features::is_self_calibration(&self.model)
    }

    /// Raw scalar firmware number from VCP `0xFF`.
    pub fn firmware_raw(&mut self) -> Option<u16> {
        self.ddc.get(features::FIRMWARE).ok().map(|v| v.max)
    }

    /// DisplayWidget Center firmware string: `MCE###` for <=100, `MCM###` for >100.
    pub fn firmware_display(&mut self) -> Option<String> {
        self.firmware_raw().map(|fw| {
            if fw <= 100 { format!("MCE{fw}") } else { format!("MCM{fw}") }
        })
    }

    /// Raw MCU firmware version from VCP `0x79` (`None` if 0 or 254 / unsupported).
    pub fn mcu_firmware_raw(&mut self) -> Option<u16> {
        self.ddc.get(features::MCU_FIRMWARE).ok().map(|v| v.current).filter(|&v| v != 0 && v != 254)
    }

    /// Captures readable writable VCP registers for Before/After Compare preview.
    pub fn capture_compare_snapshot(&mut self) -> BTreeMap<u8, u16> {
        let mut cache = HashMap::new();
        self.capture_compare_snapshot_cached(&mut cache)
    }

    /// Like [`Monitor::capture_compare_snapshot`], reusing already-read VCP values in `cache`.
    pub fn capture_compare_snapshot_cached(&mut self, cache: &mut HashMap<u8, Result<Vcp>>) -> BTreeMap<u8, u16> {
        let mut snap = BTreeMap::new();
        for f in self.features(false) {
            if matches!(f.kind, Kind::Action | Kind::Info) || f.force {
                continue;
            }
            if matches!(f.code, 0xD6 | 0xEC | 0xE2 | 0xFD) {
                continue;
            }
            if let Ok(v) = self.get_vcp_cached(f.code, cache)
                && !locked(&f, v)
            {
                snap.insert(f.code, v.current);
            }
        }
        snap
    }

    /// Restores a snapshot captured by [`Monitor::capture_compare_snapshot`].
    pub fn restore_compare_snapshot(&mut self, snap: &BTreeMap<u8, u16>) -> Result<()> {
        let mut copy = snap.clone();
        for mode_code in [features::MODE, 0xE3] {
            if let Some(m) = copy.remove(&mode_code) {
                let _ = self.ddc.set(mode_code, m);
                sleep(Duration::from_millis(250));
            }
        }
        if let Some(ct) = copy.remove(&0x14) {
            let _ = self.ddc.set(0x14, ct);
        }
        for (code, val) in copy {
            let _ = self.ddc.set(code, val);
        }
        Ok(())
    }

    fn version(&mut self) -> Option<Vcp> {
        let ddc = &mut self.ddc;
        *self.version.get_or_insert_with(|| ddc.get(features::TABLE_VERSION).ok())
    }

    /// `VCPAPI.GetVCPVersion`: 0xEF max high byte 2 means the new ASUS VCP table.
    pub fn new_table(&mut self) -> bool {
        self.version().is_some_and(|v| v.max >> 8 == 2)
    }

    /// `VCPAPI.IsASUSVendor`: the 0xEF current value is in the ASUS vendor set. Gates the private codes.
    pub fn is_asus_vcp(&mut self) -> bool {
        self.version().is_some_and(|v| features::is_asus_vendor(v.current))
    }

    pub fn get_vcp(&mut self, code: u8) -> Result<Vcp> {
        self.ddc.get(code)
    }

    pub fn set_vcp(&mut self, code: u8, value: u16) -> Result<()> {
        self.ddc.set(code, value)
    }

    fn table_features(&mut self) -> Vec<Feature> {
        let table = if self.new_table() { Table::New } else { Table::Legacy };
        features::all(&self.model).into_iter().filter(|f| f.table == Table::Any || f.table == table).collect()
    }

    /// Supported features for this monitor, in display order.
    pub fn features(&mut self, all: bool) -> Vec<Feature> {
        let mut list: Vec<Feature> = if all {
            self.table_features()
        } else {
            self.table_features().into_iter().filter(|f| self.support_reason(f).is_none()).collect()
        };
        list.sort_by_key(Feature::group_rank);
        list
    }

    /// Features the monitor doesn't expose, each with the reason (for the dev tools view).
    pub fn unsupported(&mut self) -> Vec<Support> {
        let mut list: Vec<Support> = self
            .table_features()
            .into_iter()
            .filter_map(|f| self.support_reason(&f).map(|reason| (f, reason)))
            .map(|(feature, reason)| Support { feature, reason })
            .collect();
        list.sort_by_key(|s| s.feature.group_rank());
        list
    }

    pub fn feature(&mut self, key: &str) -> Option<Feature> {
        self.table_features().into_iter().find(|f| f.key.eq_ignore_ascii_case(key))
    }

    /// `None` if the monitor exposes this feature, otherwise why it doesn't.
    pub fn support_reason(&mut self, f: &Feature) -> Option<String> {
        if features::is_private(f.code) && !self.is_asus_vcp() {
            return Some("ASUS-only setting; this isn't an ASUS monitor".into());
        }
        if f.hide_oled && self.is_oled() {
            return Some("not used on OLED panels".into());
        }

        // Without a capabilities string the monitor gets the final say (reads will tell).
        let Ok(caps) = self.capabilities() else { return None };
        let Some(values) = caps.vcp.get(&f.code) else {
            return Some(format!("not advertised (VCP 0x{:02X})", f.code));
        };
        if f.kind == Kind::Toggle && values.len() == 1 && values[0] & f.bit == 0 {
            return Some("not in the monitor's toggle set".into());
        }
        if !f.need.is_empty() && !f.need.iter().any(|v| values.contains(v)) {
            return Some("not available on this monitor".into());
        }
        if f.avoid.iter().any(|v| values.contains(v)) {
            return Some("marked not available".into());
        }
        None
    }

    fn get_vcp_cached(&mut self, code: u8, cache: &mut HashMap<u8, Result<Vcp>>) -> Result<Vcp> {
        if let Some(res) = cache.get(&code) {
            return res.clone();
        }
        let res = self.ddc.get(code);
        cache.insert(code, res.clone());
        res
    }

    pub fn read(&mut self, f: &Feature) -> Result<Reading> {
        let mut cache = HashMap::new();
        self.read_cached(f, &mut cache)
    }

    /// Like [`Monitor::read`], reusing already-fetched VCP codes in `cache` during a batch read
    /// (avoids re-reading `0xFD` across toggles, `0x14` across RGB gains, and packed registers).
    pub fn read_cached(&mut self, f: &Feature, cache: &mut HashMap<u8, Result<Vcp>>) -> Result<Reading> {
        if f.kind == Kind::Action {
            return Err(format!("{} is write-only", f.key));
        }
        let vcp = self.get_vcp_cached(f.code, cache)?;
        let mut reading = describe(f, vcp);
        // ProArt Brightness in Nits (caps `10(minHex divHex)`) and Dock Brightness +1 display.
        if f.code == 0x10 && !reading.unavailable {
            if self.product_line() == ProductLine::ProArt
                && let Ok(caps) = self.capabilities()
                && let Some((min_nits, div_nits)) = caps.brightness_nits_params()
            {
                let nits = caps::step_to_nits(vcp.current, vcp.max, min_nits, div_nits);
                reading.text = format!("{nits} (step {} / {})", vcp.current, vcp.max);
            } else if self.is_dock() {
                reading.text = format!("{} / {}", vcp.current.saturating_add(1), vcp.max.saturating_add(1));
            }
        }
        // DWC per-line slider display scaling (e.g. MainStream Color Aug ×10, ProArt Sharpness ×10, OD ×20).
        let scale = f.display_scale(self.product_line(), self.new_table(), reading.max);
        if scale > 1 && !reading.unavailable {
            reading.text = format!("{} / {}", u32::from(vcp.current) * u32::from(scale), u32::from(reading.max) * u32::from(scale));
        }
        // RGB gains only apply in the User colour-temperature preset (non-ProArt).
        if matches!(f.key, "red" | "green" | "blue") && self.product_line() != ProductLine::ProArt && !reading.unavailable {
            let user = self.get_vcp_cached(0x14, cache).map(|v| v.current & 0xFF == 0x0B).unwrap_or(true);
            if !user {
                reading.unavailable = true;
                reading.text = "set Color Temperature to User".into();
            }
        }
        Ok(reading)
    }

    /// Accepts a number (decimal or 0x hex), a choice name, `on`/`off`/`toggle` for toggles,
    /// and `+N`/`-N` steps for sliders. `force` allows disruptive features and values the
    /// monitor doesn't advertise.
    pub fn write(&mut self, f: &Feature, input: &str, force: bool) -> Result<()> {
        if f.kind == Kind::Info {
            return Err(format!("{} is read-only", f.key));
        }
        if f.force && !force {
            return Err(format!("{}: {} Use --force to do it anyway.", f.key, f.note.unwrap_or("disruptive.")));
        }

        let input = input.trim();
        match f.kind {
            // Sliders are checked against the monitor's own range, so they never wait for capabilities.
            Kind::Continuous => {
                let value = self.slider_value(f, input)?;
                self.ddc.set(f.code, value)?;
                // Blue Light Filter interacts with brightness/colour; let the panel settle before a re-read.
                if f.code == 0xE6 {
                    sleep(Duration::from_millis(100));
                }
            }
            Kind::Toggle => {
                if !force && self.support_reason(f).is_some() {
                    return Err(format!("{} does not support {}", self.model, f.key));
                }
                let value = self.toggle_value(f, input)?;
                self.ddc.set(f.code, value)?;
            }
            _ => {
                let value = self.choice_value(f, input, force)?;
                self.write_choice(f, value)?;
            }
        }
        Ok(())
    }

    fn slider_value(&mut self, f: &Feature, input: &str) -> Result<u16> {
        let Vcp { current, max } = self.ddc.get(f.code)?;
        // Hue (0x90) may report max 0 while running 0-100 (`VCPAPI.GetHue`).
        let max = if f.code == 0x90 && max == 0 { 100 } else { max };
        let number = |s: &str| parse_number(s).ok_or_else(|| format!("{} needs a number, got '{input}'", f.key));
        let target = if let Some(step) = input.strip_prefix('+') {
            i64::from(current) + number(step)?
        } else if let Some(step) = input.strip_prefix('-') {
            i64::from(current) - number(step)?
        } else {
            let n = number(input)?;
            if n > i64::from(max) {
                return Err(format!("{} goes from 0 to {max}", f.key));
            }
            n
        };
        Ok(target.clamp(0, i64::from(max)) as u16)
    }

    /// `VCPAPI.SetToggleSettingsItem`: read 0xFD, flip one bit, write it back.
    fn toggle_value(&mut self, f: &Feature, input: &str) -> Result<u16> {
        let current = self.ddc.get(f.code)?.current;
        let on = match input.to_ascii_lowercase().as_str() {
            "on" | "1" | "true" => true,
            "off" | "0" | "false" => false,
            "toggle" => current & f.bit == 0,
            _ => return Err(format!("{} takes on, off or toggle", f.key)),
        };
        Ok(if on { current | f.bit } else { current & !f.bit })
    }

    fn choice_value(&mut self, f: &Feature, input: &str, force: bool) -> Result<u16> {
        let mut value = match f.choices.iter().find(|c| c.name.eq_ignore_ascii_case(input)) {
            Some(choice) => choice.raw,
            None => parse_number(input).and_then(|n| u16::try_from(n).ok()).ok_or_else(|| {
                let names: Vec<_> = f.choices.iter().map(|c| c.name.as_str()).collect();
                format!("{} takes one of: {}", f.key, names.join(", "))
            })?,
        };

        // The app never writes HDR "off"; you turn HDR off in the OS instead.
        if f.key == "hdr" && value == 0 && !force {
            return Err("can't switch HDR off over DDC/CI; turn off HDR in your display settings".into());
        }

        if force {
            return Ok(value);
        }

        let model = self.model.clone();
        let Ok(caps) = self.capabilities() else { return Ok(value) };
        let declared = caps.vcp.get(&f.code).ok_or_else(|| format!("{model} does not support {}", f.key))?;
        if declared.is_empty() {
            return Ok(value);
        }
        // VCPAPI.SetDisplayMode: calibrated Gaming panels expose sRGB as mode 10.
        if f.code == features::MODE && value == 3 && declared.contains(&0x0A) {
            value = 10;
        }
        // 16-bit values are listed by their low byte (HDR / PIP) or high byte (ProArt presets).
        let listed = |v| declared.contains(&v);
        if listed(value) || value > 0xFF && (listed(value & 0xFF) || listed(value >> 8)) {
            Ok(value)
        } else {
            Err(format!("{model} doesn't list {input} as a value for {}. Use --force to send it anyway.", f.key))
        }
    }

    /// Writes an enum/action value, with the byte-packing, HLG two-step and mode-settle behaviours
    /// the app uses.
    fn write_choice(&mut self, f: &Feature, value: u16) -> Result<()> {
        if f.packed {
            // PIP sources and OSD shortcuts live in one byte of a 16-bit register; keep the other byte.
            let current = self.ddc.get(f.code)?.current;
            return self.ddc.set(f.code, (current & !f.mask) | (value & f.mask));
        }

        // ProArt HLG presets are a two-step write (VCPAPI.SetGameVisualByGroup): group, then 0xFF.
        if f.code == 0xE3 && matches!(value, 0x11FF | 0x12FF) {
            self.ddc.set(f.code, value & 0xFF00)?;
            sleep(Duration::from_millis(100));
        }

        self.ddc.set(f.code, value)?;

        // After a picture-mode change give the monitor a brief beat to apply it before any follow-up
        // DDC read/write; the GUI polls for slow panels separately.
        if f.code == features::MODE || (f.code == 0xE3 && f.key == "mode") {
            sleep(Duration::from_millis(150));
        }
        Ok(())
    }
}

fn describe(f: &Feature, vcp: Vcp) -> Reading {
    let mut r = Reading {
        current: vcp.current,
        max: vcp.max,
        text: String::new(),
        unavailable: locked(f, vcp),
        on: None,
        selected: None,
    };

    r.text = match f.kind {
        _ if r.unavailable => "n/a in current mode".into(),
        Kind::Continuous => {
            // Hue reports max 0 but runs 0-100 (VCPAPI.GetHue).
            let max = if f.code == 0x90 && vcp.max == 0 { 100 } else { vcp.max };
            r.max = max;
            format!("{} / {}", vcp.current, max)
        }
        Kind::Toggle => {
            let on = vcp.current & f.bit != 0;
            r.on = Some(on);
            (if on { "on" } else { "off" }).into()
        }
        Kind::Enum => match f.choice_for(vcp.current) {
            Some(choice) => {
                r.selected = Some(choice.name.clone());
                choice.label.clone()
            }
            None => format!("unknown (0x{:04X})", vcp.current),
        },
        Kind::Info if f.code == features::TABLE_VERSION => {
            let kind = if vcp.max >> 8 == 2 { "new" } else { "legacy" };
            format!("{}.{} ({kind})", vcp.max >> 8, vcp.max & 0xFF)
        }
        Kind::Info if f.code == features::FIRMWARE => {
            let tag = if vcp.max <= 100 { format!("MCE{}", vcp.max) } else { format!("MCM{}", vcp.max) };
            format!("{} ({tag}, panel {})", vcp.max, vcp.current & 0xFF)
        }
        Kind::Info if f.code == features::MCU_FIRMWARE => {
            if vcp.current == 254 { "none".into() } else { vcp.current.to_string() }
        }
        Kind::Info if f.code == features::ORIENTATION => match vcp.current {
            1 | 0xF1 => "0°".into(),
            2 | 0xF3 => "90°".into(),
            3 | 0xF2 => "180°".into(),
            4 | 0xF0 => "270°".into(),
            other => format!("0x{other:02X}"),
        },
        Kind::Info if f.code == 0xD5 => format!("{}%", vcp.current),
        _ => vcp.current.to_string(),
    };
    r
}

/// ASUS firmware answers 254 (0xFE) in the active byte for a control that's locked in the current
/// mode; some codes also report max 0. Toggles never carry this.
fn locked(f: &Feature, vcp: Vcp) -> bool {
    if f.kind == Kind::Toggle || f.code == features::MCU_FIRMWARE {
        return false;
    }
    let byte_254 = |v: u16| (f.mask & 0x00FF != 0 && v & 0xFF == 0xFE) || (f.mask & 0xFF00 != 0 && v >> 8 == 0xFE);
    if byte_254(vcp.current) || byte_254(vcp.max) {
        return true;
    }
    // HDR (new 0xE2 / legacy 0xF8) also goes dead with max 0; a slider with max 0 has nothing to move.
    match f.kind {
        Kind::Continuous if f.code != 0x90 => vcp.max == 0,
        Kind::Enum if matches!(f.code, 0xE2 | 0xF8) => vcp.max == 0,
        _ => false,
    }
}

/// Decimal or `0x` hex.
pub fn parse_number(s: &str) -> Option<i64> {
    let s = s.trim();
    match s.strip_prefix("0x").or_else(|| s.strip_prefix("0X")) {
        Some(hex) => i64::from_str_radix(hex, 16).ok(),
        None => s.parse().ok(),
    }
}

#[cfg(test)]
mod tests {
    use std::collections::HashMap;

    use super::*;
    use crate::caps::XG27ACDMS;

    /// XG27ACDMS values as read from the real monitor.
    struct Fake(HashMap<u8, Vcp>);

    impl Ddc for Fake {
        fn get(&mut self, code: u8) -> Result<Vcp> {
            self.0.get(&code).copied().ok_or_else(|| format!("0x{code:02X} unsupported"))
        }

        fn set(&mut self, code: u8, value: u16) -> Result<()> {
            self.0.get_mut(&code).map(|v| v.current = value).ok_or_else(|| format!("0x{code:02X} unsupported"))
        }

        fn capabilities(&mut self) -> Result<String> {
            Ok(XG27ACDMS.into())
        }
    }

    fn xg27acdms() -> Monitor {
        let values = [
            (0x10, 70, 100), (0x14, 0x0B, 0x0B), (0xDC, 4, 10), (0xE2, 0, 0x0104), (0xE3, 0, 15), (0xE6, 254, 254),
            (0xEC, 0, 1), (0xEF, 0xB1, 0x0217), (0xF3, 0xFE, 0xFE), (0xFD, 0x7869, 0x7879), (0xFF, 0x30, 102),
        ];
        let fake = Fake(values.iter().map(|&(code, current, max)| (code, Vcp { current, max })).collect());
        let edid = Edid { manufacturer: "AUS".into(), name: Some("XG27ACDMS".into()), serial: None };
        Monitor::new(Box::new(fake), "fake".into(), None, Some(edid), None)
    }

    fn write(m: &mut Monitor, key: &str, input: &str, force: bool) -> Result<u16> {
        let f = m.feature(key).unwrap();
        m.write(&f, input, force)?;
        Ok(m.get_vcp(f.code)?.current)
    }

    #[test]
    fn supported_features() {
        let mut m = xg27acdms();
        assert!(m.new_table() && m.is_asus_vcp() && m.is_oled());
        let keys: Vec<_> = m.features(false).iter().map(|f| f.key).collect();
        assert!(keys.contains(&"vrr") && keys.contains(&"uniform-brightness") && keys.contains(&"screen-move"));
        assert!(!keys.contains(&"od"), "OLED hides overdrive");
        assert!(!keys.contains(&"ascr"), "OLED hides ASCR");
        assert!(!keys.contains(&"kvm"), "F3(FE) means KVM not available");
    }

    #[test]
    fn non_asus_hides_private_codes() {
        let mut m = xg27acdms();
        m.version = Some(Some(Vcp { current: 1, max: 0 })); // not an ASUS vendor code
        assert!(!m.is_asus_vcp());
        // Private codes (mode, hdr) go; standard MCCS (brightness) stays.
        let reason = |m: &mut Monitor, key: &str| {
            let f = m.feature(key).unwrap();
            m.support_reason(&f)
        };
        assert!(reason(&mut m, "mode").is_some());
        assert!(reason(&mut m, "hdr").is_some());
        assert!(reason(&mut m, "brightness").is_none());
    }

    #[test]
    fn unsupported_list_has_reasons() {
        let mut m = xg27acdms();
        let un = m.unsupported();
        assert!(un.iter().any(|s| s.feature.key == "od" && s.reason.contains("OLED")));
        assert!(un.iter().any(|s| s.feature.key == "kvm"));
        assert!(un.iter().all(|s| !s.reason.is_empty()));
    }

    #[test]
    fn writes() {
        let mut m = xg27acdms();
        assert_eq!(write(&mut m, "uniform-brightness", "off", false), Ok(0x7869 & !0x40));
        assert_eq!(write(&mut m, "uniform-brightness", "toggle", false), Ok(0x7869));
        assert_eq!(write(&mut m, "brightness", "+50", false), Ok(100));
        assert_eq!(write(&mut m, "brightness", "-30", false), Ok(70));
        assert!(write(&mut m, "brightness", "101", false).is_err());
        assert_eq!(write(&mut m, "mode", "srgb", false), Ok(10));
        assert!(write(&mut m, "crosshair", "red-dot", false).is_err(), "E3 lists 00 and 07-0F only");
        assert_eq!(write(&mut m, "crosshair", "red-dot", true), Ok(1));
        assert!(write(&mut m, "reset", "reset", false).is_err());
        assert_eq!(write(&mut m, "reset", "reset", true), Ok(1));
    }

    #[test]
    fn hdr_off_is_read_only() {
        let mut m = xg27acdms();
        let hdr = m.feature("hdr").unwrap();
        assert!(m.write(&hdr, "off", false).is_err());
        assert!(m.write(&hdr, "off", true).is_ok());
    }

    #[test]
    fn readings() {
        let mut m = xg27acdms();
        let mut read = |key: &str| {
            let f = m.feature(key).unwrap();
            m.read(&f).unwrap()
        };
        assert_eq!(read("blue-light").text, "n/a in current mode");
        assert_eq!(read("mode").selected.as_deref(), Some("user"));
        assert_eq!(read("global-dimming").on, Some(true));
        assert_eq!(read("firmware").text, "102 (MCM102, panel 48)");
        assert_eq!(read("vcp-version").text, "2.23 (new)");
    }

    #[test]
    fn phase1_bugfixes_hue_mcu_nits_compare() {
        let mut m = xg27acdms();
        // Hue with max == 0 still accepts 0..=100 writes.
        if let Ok(d) = m.ddc.get(0x10) { let _ = d; }
        let values = [
            (0x10, 10, 50), (0x14, 0x05, 0x0B), (0x79, 254, 254), (0x90, 50, 0),
            (0xE3, 0x05FF, 0xFFFF), (0xEF, 0xB1, 0x0217), (0xFF, 0x30, 99),
        ];
        let fake = Fake(values.iter().map(|&(code, current, max)| (code, Vcp { current, max })).collect());
        let edid = Edid { manufacturer: "AUS".into(), name: Some("PA32UCXR".into()), serial: None };
        let mut pa = Monitor::new(Box::new(fake), "fake".into(), None, Some(edid), None);
        pa.caps = Some(Ok(Capabilities::parse("(model(PA32UCXR)vcp(10(0A 15E) 79 90 E3(05 0F) EF FF))")));

        // MCU_FIRMWARE 254 reads as "none", not "n/a in current mode".
        let mcu = pa.feature("mcu-firmware").unwrap();
        assert_eq!(pa.read(&mcu).unwrap().text, "none");

        // Firmware <= 100 formats as MCE99.
        assert_eq!(pa.firmware_display().as_deref(), Some("MCE99"));

        // Hue write succeeds when max == 0.
        assert_eq!(write(&mut pa, "hue", "75", false), Ok(75));

        // ProArt nits readout parses 10(0A 15E) -> min=10, step 10 -> 19 nits.
        let br = pa.feature("brightness").unwrap();
        assert!(pa.read(&br).unwrap().text.starts_with("19 nits"));

        // ProArt without 10(min div) sub-values (e.g. PA32QCV with plain `10` and 0..400 range) must not panic.
        let pa_plain_fake = Fake([(0x10, Vcp { current: 400, max: 400 }), (0xEF, Vcp { current: 0xB1, max: 0x0217 })].into());
        let pa_plain_edid = Edid { manufacturer: "AUS".into(), name: Some("PA32QCV".into()), serial: None };
        let mut pa_plain = Monitor::new(Box::new(pa_plain_fake), "fake".into(), None, Some(pa_plain_edid), None);
        pa_plain.caps = Some(Ok(Capabilities::parse("(model(PA32QCV)vcp(10 12 EF))")));
        let br_plain = pa_plain.feature("brightness").unwrap();
        assert_eq!(pa_plain.read(&br_plain).unwrap().text, "400 / 400");

        // Compare snapshot round-trip.
        let snap = pa.capture_compare_snapshot();
        write(&mut pa, "brightness", "25", false).unwrap();
        pa.restore_compare_snapshot(&snap).unwrap();
        assert_eq!(pa.get_vcp(0x10).unwrap().current, 10);
    }

    #[test]
    fn capabilities_and_batch_reads_avoid_duplicate_ddc_calls() {
        use std::sync::{Arc, Mutex};

        struct CountingDdc {
            values: HashMap<u8, Vcp>,
            gets: Arc<Mutex<Vec<u8>>>,
        }
        impl Ddc for CountingDdc {
            fn get(&mut self, code: u8) -> Result<Vcp> {
                self.gets.lock().unwrap().push(code);
                self.values.get(&code).copied().ok_or_else(|| format!("0x{code:02X} unsupported"))
            }
            fn set(&mut self, code: u8, value: u16) -> Result<()> {
                self.values.get_mut(&code).map(|v| v.current = value).ok_or_else(|| format!("0x{code:02X} unsupported"))
            }
            fn capabilities(&mut self) -> Result<String> {
                Ok(XG27ACDMS.into())
            }
        }

        let gets = Arc::new(Mutex::new(Vec::new()));
        let values: HashMap<u8, Vcp> = [
            (0x10, 70, 100), (0x14, 0x06, 0x0B), (0x16, 50, 100), (0x18, 50, 100), (0x1A, 50, 100),
            (0xDC, 4, 10), (0xEF, 0xB1, 0x0217), (0xFD, 0x7869, 0x7879), (0xFF, 0x30, 102),
        ]
        .into_iter()
        .map(|(c, cur, max)| (c, Vcp { current: cur, max }))
        .collect();
        let edid = Edid { manufacturer: "AUS".into(), name: Some("XG27ACDMS".into()), serial: None };
        let mut m = Monitor::new(
            Box::new(CountingDdc { values, gets: Arc::clone(&gets) }),
            "fake".into(),
            None,
            Some(edid),
            None,
        );
        m.set_use_cache(true);

        // Calling features() queries capabilities once, so 0xFF must be read at most once.
        let feats = m.features(false);
        assert!(!feats.is_empty());
        let _ = m.capabilities();
        let fw_reads = gets.lock().unwrap().iter().filter(|&&c| c == features::FIRMWARE).count();
        assert_eq!(fw_reads, 1, "capabilities() must not re-read firmware 0xFF once cached");

        // Batch read_cached across multiple toggles (0xFD) and RGB + color-temp (0x14) reads each code once.
        gets.lock().unwrap().clear();
        let mut cache = HashMap::new();
        for key in ["color-temp", "red", "green", "blue", "vrr", "uniform-brightness", "global-dimming"] {
            if let Some(f) = m.feature(key) {
                let _ = m.read_cached(&f, &mut cache);
            }
        }
        let log = gets.lock().unwrap();
        assert_eq!(log.iter().filter(|&&c| c == 0x14).count(), 1, "0x14 should be read once across color-temp + RGB");
        assert_eq!(log.iter().filter(|&&c| c == features::TOGGLES).count(), 1, "0xFD should be read once across toggles");
    }
}
