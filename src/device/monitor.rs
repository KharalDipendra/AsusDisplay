//! High-level monitor controller over [`Ddc`] with cached O(1) feature lookup,
//! inline VCP shadow state, coalesced toggle/batch writes, and ASUS hardware quirks.

use std::collections::{BTreeMap, HashMap};
use std::thread::sleep;
use std::time::Duration;

use serde::Serialize;

pub use crate::protocol::parse_number;
use crate::protocol::caps::{self, Capabilities};
use crate::protocol::catalog::{self, Feature, Kind, ProductLine};
use crate::protocol::edid::Edid;
use crate::protocol::registry::{GammaEncoding, MonitorRegistry, ProfileMatch};
use crate::protocol::{Result, Vcp, format_fw_label, parse_bool};
use crate::transport::Ddc;

pub const BLOCKED_BATCH_CODES: [u8; 10] = [0x04, 0x05, 0x06, 0x08, 0x0A, 0xD6, 0xE2, 0xE8, 0xEB, 0xEC];
pub const PIXEL_CLEANING_BIT: u16 = 0x0010;
/// How long DisplayWidget waits after a crosshair or FPS counter change before it reads the new position and limit.
const OLD_GAMEPLUS_SETTLE_MS: u64 = 300;

#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct Reading {
    pub current: u16, pub max: u16, pub text: String, pub unavailable: bool,
    #[serde(skip_serializing_if = "Option::is_none")] pub on: Option<bool>,
    #[serde(skip_serializing_if = "Option::is_none")] pub selected: Option<String>,
}

#[derive(Debug, Clone, Serialize)]
pub struct Support { #[serde(flatten)] pub feature: Feature, pub reason: String }

pub struct Monitor {
    pub id: String, pub connector: Option<String>, pub model: String, pub edid: Option<Edid>,
    product_line: ProductLine, is_oled: bool, is_dock: bool, is_self_cal: bool, is_asus: bool, usage_time_unit: catalog::UsageTimeUnit,
    profile: ProfileMatch<'static>,
    ddc: Box<dyn Ddc>, caps: Option<Result<Capabilities>>, use_cache: bool, skip_sleeps: bool,
    version: Option<Option<Vcp>>, shadow: [Option<Vcp>; 256],
    table_features: Option<Vec<Feature>>, feature_index: HashMap<&'static str, usize>, supported_indices: Option<Vec<usize>>,
}

impl Monitor {
    pub fn new(ddc: Box<dyn Ddc>, id: String, connector: Option<String>, edid: Option<Edid>, os_name: Option<String>) -> Monitor {
        let model = edid.as_ref().and_then(|e| e.name.clone()).or(os_name).unwrap_or_else(|| "unknown".into());
        let profile = MonitorRegistry::global().match_monitor(edid.as_ref().map(|e| e.manufacturer.as_str()), &model);
        Monitor {
            id, connector, edid, ddc, model, product_line: profile.product_line(), is_asus: profile.is_asus(),
            is_oled: profile.is_oled(), is_dock: profile.is_dock(), is_self_cal: profile.is_self_calibration(), usage_time_unit: profile.usage_time_unit(), profile,
            caps: None, use_cache: false, skip_sleeps: false, version: None, shadow: [None; 256],
            table_features: None, feature_index: HashMap::new(), supported_indices: None,
        }
    }

    pub fn set_use_cache(&mut self, use_cache: bool) { self.use_cache = use_cache; }
    pub fn set_skip_sleeps(&mut self, skip: bool) { self.skip_sleeps = skip; }
    #[inline] pub fn is_asus(&self) -> bool { self.is_asus }
    /// The registry's entry for this monitor: category, how far its facts are checked, and where they come from.
    #[inline] pub fn profile_match(&self) -> ProfileMatch<'static> { self.profile }
    /// Its EDID names another maker, so its private codes aren't ASUS's whatever 0xEF reads. Without an EDID, 0xEF decides.
    fn is_other_maker(&self) -> bool { self.edid.is_some() && !self.is_asus }
    #[inline] pub fn product_line(&self) -> ProductLine { self.product_line }
    #[inline] pub fn is_oled(&self) -> bool { self.is_oled }
    #[inline] pub fn is_dock(&self) -> bool { self.is_dock }
    #[inline] pub fn is_self_calibration(&self) -> bool { self.is_self_cal }
    #[inline] pub fn usage_time_unit(&self) -> catalog::UsageTimeUnit { self.usage_time_unit }
    #[inline] pub fn is_blocked_code(code: u8, new_table: bool) -> bool { BLOCKED_BATCH_CODES.contains(&code) || (!new_table && code == catalog::HDR_LEGACY) }
    #[inline] pub fn is_locked_vcp(f: &Feature, vcp: Vcp) -> bool { is_locked_vcp(f, vcp) }
    #[inline] fn delay(&self, ms: u64) { if !self.skip_sleeps { sleep(Duration::from_millis(ms)); } }
    #[inline] fn shadow_eq(&self, code: u8, val: u16) -> bool { self.shadow[usize::from(code)].is_some_and(|v| v.current == val) }

    fn raw_get(&mut self, code: u8) -> Result<Vcp> {
        let res = self.ddc.get(code);
        if let Ok(v) = res {
            self.shadow[usize::from(code)] = Some(v);
            if code == catalog::TABLE_VERSION && self.version.is_none() { self.version = Some(Some(v)); }
        }
        res
    }

    fn raw_set(&mut self, code: u8, value: u16) -> Result<()> {
        self.ddc.set(code, value)?;
        let (is_mode, idx) = (code == catalog::MODE || (code == catalog::PROART_PRESET && self.product_line == ProductLine::ProArt), usize::from(code));
        let old = matches!(code, catalog::OLD_CROSSHAIR | 0xEE | 0xF6 | catalog::OLD_DYNAMIC_DIMMING | catalog::OLD_BLUE_LIGHT) && self.old_layout();
        let max = self.shadow[idx].map_or(0, |p| p.max);
        // On the old layout 0xEC is the crosshair, and turning Blue Light on loads Racing's defaults: as good as a mode change.
        if is_mode || matches!(code, 0x04 | 0x05 | 0x06 | 0x08 | 0x0A) || (code == catalog::RESET_MODE && !old) || (code == catalog::OLD_BLUE_LIGHT && old) {
            self.shadow = [None; 256];
            if is_mode && !(code == catalog::PROART_PRESET && matches!(value, 0x1100 | 0x1200)) { self.shadow[idx] = Some(Vcp { current: value, max }); }
        } else {
            for &c in match code { catalog::BLUE_LIGHT => &[catalog::BRIGHTNESS, catalog::BLUE_GAIN][..], catalog::COLOR_TEMP => &[catalog::RED_GAIN, catalog::GREEN_GAIN, catalog::BLUE_GAIN][..],
                catalog::OLD_DYNAMIC_DIMMING if old => &[catalog::OLD_ASCR][..], _ if old => &catalog::OLD_GAMEPLUS[..], _ => &[] } {
                self.shadow[usize::from(c)] = None;
            }
            self.shadow[idx] = Some(Vcp { current: value, max });
        }
        Ok(())
    }

    pub fn capabilities(&mut self) -> Result<&Capabilities> {
        if self.caps.is_none() {
            let live_fw = self.use_cache.then(|| self.shadow[usize::from(catalog::FIRMWARE)].or_else(|| self.raw_get(catalog::FIRMWARE).ok()).map(|v| v.max)).flatten();
            let key = self.use_cache.then(|| caps::cache_key(&self.model, self.edid.as_ref().and_then(|e| e.serial.as_deref()))).flatten();
            self.caps = Some(if let Some(c) = key.as_deref().and_then(|k| caps::load_cached_with_fw(k, live_fw)) { Ok(Capabilities::parse(&c)) } else {
                match self.ddc.capabilities() {
                    Ok(raw) => { if let Some(k) = &key { caps::save_cached_with_fw(k, &raw, live_fw); } Ok(Capabilities::parse(&raw)) }
                    Err(e) => self.profile.stand_in_caps().map(Capabilities::parse).ok_or(e),
                }
            });
        }
        self.caps.as_ref().expect("caps").as_ref().map_err(Clone::clone)
    }

    pub fn firmware_raw(&mut self) -> Option<u16> { self.raw_get(catalog::FIRMWARE).ok().map(|v| v.max) }
    pub fn firmware_display(&mut self) -> Option<String> { self.firmware_raw().map(format_fw_label) }
    pub fn mcu_firmware_raw(&mut self) -> Option<u16> { (!self.is_dock).then(|| self.raw_get(catalog::MCU_FIRMWARE).ok().map(|v| v.current).filter(|&v| v != 0 && v != 254)).flatten() }
    fn version(&mut self) -> Option<Vcp> { *self.version.get_or_insert_with(|| self.ddc.get(catalog::TABLE_VERSION).ok().inspect(|&v| self.shadow[usize::from(catalog::TABLE_VERSION)] = Some(v))) }
    pub fn new_table(&mut self) -> bool { self.version().is_some_and(|v| v.max >> 8 == 2) }
    /// The older DisplayWidget code layout (see [`catalog::old_layout_features`]). An unreadable 0xEF never selects it: on a current
    /// monitor its crosshair code is Reset Mode.
    pub fn old_layout(&mut self) -> bool {
        self.product_line == ProductLine::Gaming && self.edid.as_ref().is_some_and(|e| MonitorRegistry::global().is_asus_manufacturer(&e.manufacturer)) && self.version().is_some_and(|v| !catalog::is_asus_vendor(v.current))
            && self.capabilities().is_ok_and(|c| c.values(catalog::MODE).is_some_and(catalog::has_old_layout_modes))
    }
    /// Codes that undo, compare and profiles must not write. On the old layout only its own settings pass, since other codes mean something else there,
    /// and of those never the button locks, power light or standby USB power (the same rule as for 0xFC on current monitors).
    pub fn is_blocked(&mut self, code: u8) -> bool {
        if self.old_layout() {
            self.ensure_catalog();
            return !self.table_features.as_ref().expect("catalog").iter().any(|f| f.code == code && !f.force && !matches!(f.kind, Kind::Action | Kind::Info)
                && !matches!(f.key, "key-lock" | "power-key-lock" | "power-indicator" | "usb-hub"));
        }
        let nt = self.new_table();
        Self::is_blocked_code(code, nt) || (catalog::is_private(code) && (self.is_other_maker() || self.capabilities().is_err()))
    }
    pub fn is_asus_vcp(&mut self) -> bool { !self.is_other_maker() && self.version().is_some_and(|v| catalog::is_asus_vendor(v.current)) }
    pub fn get_vcp(&mut self, code: u8) -> Result<Vcp> { self.raw_get(code) }
    pub fn set_vcp(&mut self, code: u8, value: u16) -> Result<()> { self.raw_set(code, value) }

    pub fn read_vcp_cached(&mut self, code: u8, cache: &mut HashMap<u8, Result<Vcp>>) -> Result<Vcp> {
        if let Some(res) = cache.get(&code) { return res.clone(); }
        let res = if code == catalog::TABLE_VERSION && let Some(Some(v)) = self.version && !self.old_layout() { Ok(v) } else { self.raw_get(code) };
        cache.insert(code, res.clone());
        res
    }

    pub fn select_indices(monitors: &[Monitor], selector: Option<&str>) -> Result<Vec<usize>> {
        if monitors.is_empty() { return Err("no DDC/CI monitors found".into()); }
        let Some(raw) = selector else { return Ok(vec![0]); };
        let s = raw.trim();
        if s.is_empty() { return Err("monitor selector cannot be empty".into()); }
        if s.eq_ignore_ascii_case("all") { return Ok((0..monitors.len()).collect()); }
        if s.bytes().all(|b| b.is_ascii_digit()) && let Ok(i) = s.parse::<usize>() { return if i < monitors.len() { Ok(vec![i]) } else { Err(format!("no monitor {i}, see 'list'")) }; }
        let nl = (!s.is_ascii()).then(|| s.to_lowercase());
        let found: Vec<usize> = monitors.iter().enumerate().filter_map(|(i, m)| {
            let fields = [m.id.as_str(), m.connector.as_deref().unwrap_or(""), m.edid.as_ref().and_then(|e| e.serial.as_deref()).unwrap_or("")];
            let hit = match &nl {
                Some(l) => m.model.to_lowercase().contains(l) || fields.iter().any(|v| v.to_lowercase() == *l),
                None => contains_ascii_ci(m.model.as_bytes(), s.as_bytes()) || fields.iter().any(|v| v.eq_ignore_ascii_case(s)),
            };
            hit.then_some(i)
        }).collect();
        if found.is_empty() { Err(format!("no monitor matches '{s}', see 'list'")) } else { Ok(found) }
    }

    fn ensure_catalog(&mut self) {
        if self.table_features.is_some() { return; }
        let mut feats = if self.old_layout() { catalog::old_layout_features(&self.model) } else { let nt = self.new_table(); catalog::all_for_table(&self.model, nt) };
        if self.is_other_maker() { feats.retain(|f| !is_asus_only(f)); }
        feats.sort_by_key(Feature::group_rank);
        self.feature_index = feats.iter().enumerate().map(|(i, f)| (f.key, i)).collect();
        self.table_features = Some(feats);
    }

    fn support_context(&mut self) -> (bool, bool) { let a = self.is_asus_vcp() || self.old_layout(); let _ = self.capabilities(); (a, self.is_oled) }

    pub fn feature_ref(&mut self, key: &str) -> Option<&Feature> {
        self.ensure_catalog();
        let idx = self.feature_index.get(key).copied().or_else(|| {
            if key.len() > 64 || !key.bytes().any(|b| b.is_ascii_uppercase()) { return None; }
            let mut buf = [0u8; 64];
            for (d, &s) in buf.iter_mut().zip(key.as_bytes()) { *d = s.to_ascii_lowercase(); }
            std::str::from_utf8(&buf[..key.len()]).ok().and_then(|lo| self.feature_index.get(lo).copied())
        })?;
        self.table_features.as_ref()?.get(idx)
    }
    pub fn feature(&mut self, key: &str) -> Option<Feature> { self.feature_ref(key).cloned() }

    pub fn features(&mut self, all: bool) -> Vec<Feature> {
        self.ensure_catalog();
        if all { return self.table_features.as_ref().expect("catalog").clone(); }
        if self.supported_indices.is_none() {
            let (asus, oled) = self.support_context();
            let caps = self.caps.as_ref().and_then(|r| r.as_ref().ok());
            self.supported_indices = Some(self.table_features.as_ref().expect("catalog").iter().enumerate().filter_map(|(i, f)| support_reason_with(f, asus, oled, caps).is_none().then_some(i)).collect());
        }
        let feats = self.table_features.as_ref().expect("catalog");
        self.supported_indices.as_ref().expect("supported").iter().map(|&i| feats[i].clone()).collect()
    }
    pub fn unsupported(&mut self) -> Vec<Support> {
        self.ensure_catalog();
        let (asus, oled) = self.support_context();
        let caps = self.caps.as_ref().and_then(|r| r.as_ref().ok());
        self.table_features.as_ref().expect("catalog").iter().filter_map(|f| support_reason_with(f, asus, oled, caps).map(|reason| Support { feature: f.clone(), reason })).collect()
    }
    pub fn support_reason(&mut self, f: &Feature) -> Option<String> { let (a, o) = self.support_context(); support_reason_with(f, a, o, self.caps.as_ref().and_then(|r| r.as_ref().ok())) }

    pub fn read(&mut self, f: &Feature) -> Result<Reading> { self.read_cached(f, &mut HashMap::new()) }

    pub fn read_cached(&mut self, f: &Feature, cache: &mut HashMap<u8, Result<Vcp>>) -> Result<Reading> {
        if f.kind == Kind::Action { return Err(format!("{} is write-only", f.key)); }
        let vcp = self.read_vcp_cached(f.code, cache)?;
        let mut r = describe(f, vcp);
        if !r.unavailable {
            if matches!(f.key, "crosshair-x" | "crosshair-y") {
                let crosshair = self.read_vcp_cached(catalog::OLD_CROSSHAIR, cache).ok();
                r.max = self.crosshair_max(vcp, crosshair);
                r.text = format!("{} / {}", r.current, r.max);
            }
            if f.code == catalog::USAGE_HOURS {
                r.text = catalog::format_usage_time(vcp.current, self.usage_time_unit);
            } else if f.code == catalog::BRIGHTNESS {
                if self.product_line == ProductLine::ProArt && let Ok(c) = self.capabilities() && let Some((lo, div)) = c.brightness_nits_params() {
                    r.text = format!("{} (step {} / {})", caps::step_to_nits(vcp.current, vcp.max, lo, div), vcp.current, vcp.max);
                } else if self.is_dock { r.text = format!("{} / {}", vcp.current.saturating_add(1), vcp.max.saturating_add(1)); }
            }
            let scale = f.display_scale(self.product_line, self.new_table(), r.max);
            if scale > 1 { r.text = format!("{} / {}", u32::from(vcp.current) * u32::from(scale), u32::from(r.max) * u32::from(scale)); }
            // Like the OSD, the proximity screen-off time only applies while a detection distance is set.
            if f.key == "proximity-timer" && vcp.current & 0x00FF == 0 {
                (r.unavailable, r.text) = (true, "turn on the detection distance first".into());
            }
            // Old layout: these positions do nothing while what they move is off, and ASUS's app won't lock the buttons while GamePlus is on screen.
            if let Some(why) = match f.key {
                "crosshair-x" | "crosshair-y" if self.any_on(&[catalog::OLD_CROSSHAIR], cache) == Some(false) => Some("turn on a crosshair first"),
                "timer-x" | "timer-y" if self.any_on(&[0xEE, 0xF6], cache) == Some(false) => Some("turn on the timer or FPS counter first"),
                "key-lock" if f.code == catalog::OLD_KEY_LOCK && vcp.current == 0 && self.any_on(&[catalog::OLD_CROSSHAIR, 0xEE, 0xF6], cache) == Some(true) => Some("turn off the crosshair, timer and FPS counter first"),
                _ => None,
            } { (r.unavailable, r.text) = (true, why.into()); }
            if matches!(f.key, "red" | "green" | "blue") && self.product_line != ProductLine::ProArt && !self.read_vcp_cached(catalog::COLOR_TEMP, cache).map(|v| (v.current & 0xFF) == 0x0B).unwrap_or(true) {
                (r.unavailable, r.text) = (true, "set Color Temperature to User".into());
            }
        }
        Ok(r)
    }

    /// Whether any of these codes reads above zero, or `None` when that can't be told because one didn't answer.
    fn any_on(&mut self, codes: &[u8], cache: &mut HashMap<u8, Result<Vcp>>) -> Option<bool> {
        let read: Vec<u16> = codes.iter().filter_map(|&c| self.read_vcp_cached(c, cache).ok()).map(|v| v.current).collect();
        if read.iter().any(|&v| v != 0) { Some(true) } else { (read.len() == codes.len()).then_some(false) }
    }

    pub fn write(&mut self, f: &Feature, input: &str, force: bool) -> Result<()> {
        if f.kind == Kind::Info { return Err(format!("{} is read-only", f.key)); }
        if f.force && !force { return Err(format!("{}: {} Use --force to do it anyway.", f.key, f.note.unwrap_or("disruptive."))); }
        if !force && needs_caps(f) && self.capabilities().is_err() { return Err(format!("{} didn't say which settings it has, so {} may mean something else on it. Use --force to send it anyway.", self.model, f.key)); }
        let input = input.trim();
        match f.kind {
            Kind::Continuous if f.packed => { let v = self.packed_slider_raw(f, input)?; self.raw_set(f.code, v)?; }
            Kind::Continuous => { let v = self.slider_value(f, input)?; self.raw_set(f.code, v)?; if f.key == "blue-light" { self.delay(if f.code == catalog::OLD_BLUE_LIGHT { 300 } else { 100 }); } }
            Kind::Toggle => { if !force && self.support_reason(f).is_some() { return Err(format!("{} does not support {}", self.model, f.key)); } let v = self.toggle_value(f, input)?; self.raw_set(f.code, v)?; }
            _ => { let v = self.choice_value(f, input, force)?; self.write_choice(f, v)?; }
        }
        Ok(())
    }

    pub fn write_toggles_batch(&mut self, toggles: &[(u16, bool)]) -> Result<()> {
        if toggles.is_empty() { return Ok(()); }
        let cur = self.raw_get(catalog::TOGGLES)?.current;
        let next = toggles.iter().fold(cur, |acc, &(b, on)| if on { acc | b } else { acc & !b });
        if next != cur { self.raw_set(catalog::TOGGLES, next)?; }
        Ok(())
    }

    pub fn apply_vcp_batch(&mut self, values: &BTreeMap<u8, u16>, skip_unchanged: bool) -> Result<usize> {
        let mut pending: BTreeMap<u8, u16> = values.iter().filter(|&(&c, _)| !self.is_blocked(c)).map(|(&c, &v)| (c, v)).collect();
        let old = self.old_layout();
        let (mut applied, mode_code) = (0usize, if self.product_line == ProductLine::ProArt { catalog::PROART_PRESET } else { catalog::MODE });
        if old && pending.get(&catalog::OLD_BLUE_LIGHT) == Some(&0) {
            pending.remove(&catalog::OLD_BLUE_LIGHT);
            let cur = self.shadow[usize::from(catalog::OLD_BLUE_LIGHT)].map(|v| v.current).or_else(|| self.raw_get(catalog::OLD_BLUE_LIGHT).ok().map(|v| v.current));
            if !(skip_unchanged && cur == Some(0)) {
                self.raw_set(catalog::OLD_BLUE_LIGHT, 0)?; applied += 1; self.delay(1000);
            }
        }
        if let Some(target) = pending.remove(&mode_code) {
            let cur = self.shadow[usize::from(mode_code)].map(|v| v.current).or_else(|| self.raw_get(mode_code).ok().map(|v| v.current));
            let unchanged = cur == Some(target);
            if !(skip_unchanged && unchanged) {
                if mode_code == catalog::PROART_PRESET && matches!(target, 0x11FF | 0x12FF) { self.raw_set(mode_code, target & 0xFF00)?; self.delay(100); }
                self.raw_set(mode_code, target)?; applied += 1; self.delay(if unchanged { 150 } else { 1000 });
            }
        }
        if !old && let Some(temp) = pending.remove(&catalog::COLOR_TEMP) && !(skip_unchanged && self.shadow_eq(catalog::COLOR_TEMP, temp)) { self.raw_set(catalog::COLOR_TEMP, temp)?; applied += 1; }
        let (saved_b, saved_blue, mut wrote_blf) = (pending.get(&catalog::BRIGHTNESS).copied(), pending.get(&catalog::BLUE_GAIN).copied(), false);
        let mut order: Vec<(u8, u16)> = pending.into_iter().collect();
        // Old layout: first what changes other settings (Blue Light loads Racing's defaults, Dynamic Dimming turns ASCR off), last GamePlus.
        // Its items switch each other off, so off goes before on, and a position only holds once its item is on.
        if old { order.sort_by_key(|&(c, v)| match c { catalog::OLD_BLUE_LIGHT => 0, catalog::COLOR_TEMP | catalog::OLD_DYNAMIC_DIMMING => 1, 0x95..=0x98 => 5, c if catalog::OLD_GAMEPLUS.contains(&c) => 3 + u8::from(v != 0), _ => 2 }); }
        let mut gameplus_changed = false;
        for (code, value) in order {
            if matches!(code, 0x95..=0x98) && std::mem::take(&mut gameplus_changed) { self.delay(OLD_GAMEPLUS_SETTLE_MS); }
            if code == catalog::TOGGLES {
                let safe_mask: u16 = self.features(false).into_iter()
                    .filter(|f| f.code == catalog::TOGGLES && f.kind == Kind::Toggle && !f.force)
                    .fold(0u16, |acc, f| acc | f.bit) & !PIXEL_CLEANING_BIT;
                if safe_mask != 0 {
                    let cur = self.raw_get(catalog::TOGGLES)?.current;
                    let next = ((cur & !safe_mask) | (value & safe_mask)) & !PIXEL_CLEANING_BIT;
                    if skip_unchanged && next == cur { continue; }
                    self.raw_set(catalog::TOGGLES, next)?; applied += 1;
                    continue;
                }
            }
            let safe = if code == catalog::TOGGLES { value & !PIXEL_CLEANING_BIT } else { value };
            if skip_unchanged && (self.shadow_eq(code, safe) || (old && catalog::OLD_GAMEPLUS.contains(&code) && self.raw_get(code).is_ok_and(|v| v.current == safe))) { continue; }
            self.raw_set(code, safe)?; applied += 1; wrote_blf |= code == catalog::BLUE_LIGHT;
            if old { if code == catalog::OLD_BLUE_LIGHT { self.delay(1000); } gameplus_changed |= matches!(code, catalog::OLD_CROSSHAIR | 0xEE | 0xF6); }
        }
        if wrote_blf && (saved_b.is_some() || saved_blue.is_some()) {
            self.delay(150);
            for (c, opt) in [(catalog::BRIGHTNESS, saved_b), (catalog::BLUE_GAIN, saved_blue)] { if let Some(v) = opt { self.raw_set(c, v)?; applied += 1; } }
        }
        Ok(applied)
    }

    pub fn is_undo_excluded_key(key: &str) -> bool {
        matches!(
            key,
            "input" | "kvm" | "power" | "hdr" | "volume" | "language"
                | "osd-shortcut-1" | "osd-shortcut-2"
                | "mute" | "power-indicator" | "power-key-lock" | "key-lock" | "usb-hub" | "auto-input" | "osd-timeout" | "osd-transparency"
                | "pip-mode" | "pip-source-a" | "pip-source-b" | "pip-mode-a" | "pip-mode-b"
                | "rest-reminder" | "pixel-clean-reminder" | "screen-move"
                | "proximity-distance" | "proximity-timer"
                | "pd-in" | "pd-out" | "power-saving"
        )
    }

    pub fn is_undoable_feature(&mut self, f: &Feature) -> bool {
        !matches!(f.kind, Kind::Action | Kind::Info)
            && !f.force
            && !self.is_blocked(f.code)
            && !Self::is_undo_excluded_key(f.key)
    }

    pub fn capture_undo_snapshot(&mut self) -> BTreeMap<u8, u16> { self.capture_undo_snapshot_cached(&mut HashMap::new()) }

    pub fn capture_undo_snapshot_cached(&mut self, cache: &mut HashMap<u8, Result<Vcp>>) -> BTreeMap<u8, u16> {
        let (mut snap, mut locked_codes) = (BTreeMap::new(), [false; 256]);
        for f in self.features(false) {
            if matches!(f.kind, Kind::Action | Kind::Info) || f.force || self.is_blocked(f.code) || Self::is_undo_excluded_key(f.key) { continue; }
            if f.code == catalog::TOGGLES {
                if let Ok(v) = self.read_vcp_cached(catalog::TOGGLES, cache) { snap.insert(catalog::TOGGLES, v.current & !PIXEL_CLEANING_BIT); }
                continue;
            }
            if let Ok(v) = self.read_vcp_cached(f.code, cache) {
                if is_locked_vcp(&f, v) { locked_codes[usize::from(f.code)] = true; snap.remove(&f.code); }
                else if !locked_codes[usize::from(f.code)] { snap.insert(f.code, v.current); }
            }
        }
        snap
    }

    pub fn capture_compare_snapshot(&mut self) -> BTreeMap<u8, u16> { self.capture_compare_snapshot_cached(&mut HashMap::new()) }

    pub fn capture_compare_snapshot_cached(&mut self, cache: &mut HashMap<u8, Result<Vcp>>) -> BTreeMap<u8, u16> {
        let (mut snap, mut locked_codes) = (BTreeMap::new(), [false; 256]);
        for f in self.features(false) {
            if matches!(f.kind, Kind::Action | Kind::Info) || f.force || matches!(f.code, catalog::INPUT_SOURCE | 0xF3 | catalog::TOGGLES | 0xFC) || self.is_blocked(f.code) { continue; }
            if let Ok(v) = self.read_vcp_cached(f.code, cache) {
                if is_locked_vcp(&f, v) { locked_codes[usize::from(f.code)] = true; snap.remove(&f.code); }
                else if !locked_codes[usize::from(f.code)] { snap.insert(f.code, v.current); }
            }
        }
        snap
    }

    pub fn restore_compare_snapshot(&mut self, snap: &BTreeMap<u8, u16>) -> Result<()> { self.apply_vcp_batch(snap, true).map(|_| ()) }

    /// The real end of a crosshair position slider: the monitor's own limit can be too low (see [`catalog::old_crosshair_extra`]),
    /// and its menu may already have moved the crosshair past it.
    fn crosshair_max(&self, position: Vcp, crosshair: Option<Vcp>) -> u16 {
        position.max.saturating_add(crosshair.map_or(0, |c| catalog::old_crosshair_extra(&self.model, c.current))).max(position.current)
    }

    fn slider_value(&mut self, f: &Feature, input: &str) -> Result<u16> {
        let bad = || format!("{} needs a number, got '{input}'", f.key);
        let is_crosshair = matches!(f.key, "crosshair-x" | "crosshair-y");
        let crosshair = if is_crosshair { self.shadow[usize::from(catalog::OLD_CROSSHAIR)].or_else(|| self.raw_get(catalog::OLD_CROSSHAIR).ok()) } else { None };
        if let Some((add, step)) = input.strip_prefix('+').map(|s| (true, s)).or_else(|| input.strip_prefix('-').map(|s| (false, s))) {
            let delta = parse_number(step).filter(|&n| n >= 0).ok_or_else(bad)?;
            let vcp = self.raw_get(f.code)?;
            let (cur, max) = (i64::from(vcp.current), if is_crosshair { self.crosshair_max(vcp, crosshair) } else { eff_max(f, vcp.max) });
            return Ok((if add { cur.saturating_add(delta) } else { cur.saturating_sub(delta) }).clamp(0, i64::from(max)) as u16);
        }
        let n = parse_number(input).ok_or_else(bad)?;
        let vcp = match self.shadow[usize::from(f.code)] { Some(v) if v.max > 0 => v, _ => self.raw_get(f.code)? };
        let max = if is_crosshair { self.crosshair_max(vcp, crosshair) } else { eff_max(f, vcp.max) };
        if n < 0 || n > i64::from(max) { return Err(format!("{} goes from 0 to {max}", f.key)); }
        Ok(n as u16)
    }

    /// A slider that owns one byte of a shared code (e.g. OSD timeout and transparency in 0xE9): checks the input against
    /// that byte's own range and returns the whole code's new value with the other byte left as it is.
    fn packed_slider_raw(&mut self, f: &Feature, input: &str) -> Result<u16> {
        let bad = || format!("{} needs a number, got '{input}'", f.key);
        let raw = self.raw_get(f.code)?;
        let (part, shift) = (packed_slider_part(f, raw), f.mask.trailing_zeros());
        let cur = i64::from(part.current);
        let n = match input.strip_prefix('+').map(|s| (true, s)).or_else(|| input.strip_prefix('-').map(|s| (false, s))) {
            Some((add, step)) => { let d = parse_number(step).filter(|&n| n >= 0).ok_or_else(bad)?; (if add { cur.saturating_add(d) } else { cur.saturating_sub(d) }).clamp(0, i64::from(part.max)) }
            None => { let n = parse_number(input).ok_or_else(bad)?; if n < 0 || n > i64::from(part.max) { return Err(format!("{} goes from 0 to {}", f.key, part.max)); } n }
        };
        Ok((raw.current & !f.mask) | (((n as u16) << shift) & f.mask))
    }

    fn toggle_value(&mut self, f: &Feature, input: &str) -> Result<u16> {
        let cur = self.raw_get(f.code)?.current;
        let on = parse_bool(input).or_else(|| input.eq_ignore_ascii_case("toggle").then_some(cur & f.bit == 0))
            .ok_or_else(|| format!("{} takes on, off or toggle", f.key))?;
        Ok(if on { cur | f.bit } else { cur & !f.bit })
    }

    /// Whether VCP `0x72` (Gamma) uses low-byte encoding (`0x0078`) rather than high-byte (`0x7800`).
    /// Low-byte caps (`72(50 64 78 8C A0)`, e.g. XG27ACS/PG39WCDM) choose low byte; high-byte caps (`72(5000 ...)`)
    /// choose high byte; bare `72` caps inspect the live/cached reading, then the verified profile, defaulting to high byte.
    fn gamma_low_byte(&mut self) -> bool {
        if let Ok(caps) = self.capabilities() && let Some(vals) = caps.values(catalog::GAMMA) && !vals.is_empty() {
            return vals.iter().all(|&v| v <= 0xFF);
        }
        let vcp = self.shadow[usize::from(catalog::GAMMA)].or_else(|| self.raw_get(catalog::GAMMA).ok());
        if let Some(v) = vcp && v.current > 0 && v.current != 0xFE {
            return v.current <= 0xFF && (v.max >> 8) == 0;
        }
        self.profile.gamma_encoding() == Some(GammaEncoding::LowByte)
    }

    fn choice_value(&mut self, f: &Feature, input: &str, force: bool) -> Result<u16> {
        let named = f.choices.iter().find(|c| c.name.eq_ignore_ascii_case(input)).map(|c| c.raw);
        let mut value = named
            .or_else(|| parse_number(input).and_then(|n| u16::try_from(n).ok()).map(|v| {
                if f.mask == 0xFF00 && f.code != catalog::GAMMA && v > 0 && v <= 0xFF { v << 8 } else { v }
            }))
            .ok_or_else(|| format!("{} takes one of: {}", f.key, f.choices.iter().map(|c| c.name.as_ref()).collect::<Vec<_>>().join(", ")))?;
        if f.code == catalog::GAMMA && f.mask == 0xFF00 && (named.is_some() || !force) {
            let low = self.gamma_low_byte();
            value = if low {
                if value > 0xFF && (value & 0xFF) == 0 { value >> 8 } else { value }
            } else if value > 0 && value <= 0xFF {
                value << 8
            } else {
                value
            };
        }
        if f.key == "hdr" && value == 0 && !force { return Err("can't switch HDR off over DDC/CI; turn off HDR in your display settings".into()); }
        if force { return Ok(value); }
        let (model, line) = (self.model.clone(), self.product_line);
        let Ok(caps) = self.capabilities() else { return Ok(value) };
        let declared = caps.values(f.code).ok_or_else(|| format!("{model} does not support {}", f.key))?;
        if declared.is_empty() { return Ok(value); }
        if line == ProductLine::Gaming && f.code == catalog::MODE && value == 3 && declared.contains(&0x0A) { value = 10; }
        if choice_is_declared(f, value, declared) { Ok(value) }
        else { Err(format!("{model} doesn't list {input} as a value for {}. Use --force to send it anyway.", f.key)) }
    }

    fn write_choice(&mut self, f: &Feature, value: u16) -> Result<()> {
        if f.packed {
            let cur = self.raw_get(f.code)?.current;
            self.raw_set(f.code, (cur & !f.mask) | (value & f.mask))?;
            if f.code == catalog::MODE { self.delay(150); }
            return Ok(());
        }
        let proart_mode = f.code == catalog::PROART_PRESET && f.key == "mode";
        if proart_mode && matches!(value, 0x11FF | 0x12FF) { self.raw_set(f.code, value & 0xFF00)?; self.delay(100); }
        self.raw_set(f.code, value)?;
        if f.code == catalog::MODE || proart_mode { self.delay(150); }
        // Every caller may read or write a position or ASCR next.
        if matches!(f.code, catalog::OLD_CROSSHAIR | 0xEE | 0xF6 | catalog::OLD_DYNAMIC_DIMMING) && self.old_layout() { self.delay(OLD_GAMEPLUS_SETTLE_MS); }
        Ok(())
    }
}

/// The byte a packed slider owns, shifted down: current and max of 0x141E/0x6478 read as 0x1E/0x78 for mask 0x00FF.
fn packed_slider_part(f: &Feature, v: Vcp) -> Vcp {
    if !(f.packed && f.kind == Kind::Continuous) { return v; }
    let shift = f.mask.trailing_zeros();
    Vcp { current: (v.current & f.mask) >> shift, max: (v.max & f.mask) >> shift }
}

pub fn choice_is_declared(f: &Feature, value: u16, declared: &[u16]) -> bool {
    if declared.is_empty() || declared.contains(&value) { return true; }
    if f.code == catalog::GAMMA {
        if value > 0xFF && (value & 0xFF) != 0 { return false; }
        let b = catalog::gamma_byte(value);
        return declared.iter().any(|&d| catalog::gamma_byte(d) == b);
    }
    if f.key == "hdr" {
        let (has_groups, lo, grp) = (declared.iter().any(|&v| v > 0xFF && (v & 0xFF) == 0), value & 0xFF, value & 0xFF00);
        return if has_groups && grp != 0 { declared.contains(&grp) && declared.contains(&lo) } else { declared.contains(&lo) };
    }
    if f.mask == 0xFF00 || (f.code == catalog::PROART_PRESET && f.key == "mode") { return declared.contains(&(value >> 8)); }
    f.mask == 0x00FF && declared.contains(&(value & 0xFF))
}

/// On ASUS's own codes, or on a code ASUS gave its own meaning.
fn is_asus_only(f: &Feature) -> bool { catalog::is_private(f.code) || f.group == "Spatial" || matches!(f.code, catalog::PD_IN | catalog::PD_OUT) }
/// Without the monitor's list, offering or changing one of these would be a guess; standard MCCS settings are safe to try.
fn needs_caps(f: &Feature) -> bool { f.kind != Kind::Info && is_asus_only(f) }

fn support_reason_with(f: &Feature, is_asus_vcp: bool, is_oled: bool, caps: Option<&Capabilities>) -> Option<String> {
    if catalog::is_private(f.code) && !is_asus_vcp { return Some("ASUS-only setting; this isn't an ASUS monitor".into()); }
    if f.hide_oled && is_oled { return Some("not used on OLED panels".into()); }
    let Some(caps) = caps else { return needs_caps(f).then(|| "the monitor didn't say which settings it has".into()) };
    let Some(values) = caps.values(f.code) else { return Some(format!("not advertised (VCP 0x{:02X})", f.code)); };
    if f.kind == Kind::Toggle && values.len() == 1 && values[0] & f.bit == 0 { return Some("not in the monitor's toggle set".into()); }
    if !f.need.is_empty() && !f.need.iter().any(|v| values.contains(v)) { return Some("not available on this monitor".into()); }
    if f.avoid.iter().any(|v| values.contains(v)) { return Some("marked not available".into()); }
    None
}

fn eff_max(f: &Feature, max: u16) -> u16 { if f.code == catalog::HUE && max == 0 { 100 } else { max } }

fn describe(f: &Feature, vcp: Vcp) -> Reading {
    let mut r = Reading { current: vcp.current, max: vcp.max, text: String::new(), unavailable: is_locked_vcp(f, vcp), on: None, selected: None };
    r.text = match f.kind {
        _ if r.unavailable => if matches!(f.group, "Picture" | "Color" | "Gaming" | "GamePlus" | "HDR") { "n/a in current mode" } else { "n/a" }.into(),
        Kind::Continuous if f.packed => { let p = packed_slider_part(f, vcp); (r.current, r.max) = (p.current, p.max); format!("{} / {}", p.current, p.max) }
        Kind::Continuous => { r.max = eff_max(f, vcp.max); format!("{} / {}", vcp.current, r.max) }
        Kind::Toggle => { let on = vcp.current & f.bit != 0; r.on = Some(on); (if on { "on" } else { "off" }).into() }
        Kind::Enum => match f.choice_for(vcp.current) {
            Some(c) => { r.selected = Some(c.name.as_ref().into()); c.label.as_ref().into() }
            // MCCS 2.2a 0x14 Color Preset: 0x01 = sRGB, 0x02 = Display Native. Monitors in sRGB/sRGB Cal mode can report
            // these on read-back even when caps omit them; decode read-only without offering them as writable choices.
            None if f.code == catalog::COLOR_TEMP && (vcp.current & f.mask) == 0x01 => "sRGB".into(),
            None if f.code == catalog::COLOR_TEMP && (vcp.current & f.mask) == 0x02 => "Native".into(),
            None => format!("unknown (0x{:04X})", vcp.current),
        },
        Kind::Info if f.code == catalog::TABLE_VERSION => format!("{}.{} ({})", vcp.max >> 8, vcp.max & 0xFF, if vcp.max >> 8 == 2 { "new" } else { "legacy" }),
        Kind::Info if f.code == catalog::FIRMWARE => format!("{} ({}, panel {})", vcp.max, format_fw_label(vcp.max), vcp.current & 0xFF),
        Kind::Info if f.key == "mcu-firmware" => if vcp.current == 254 { "none".into() } else { vcp.current.to_string() },
        Kind::Info if f.code == catalog::ORIENTATION => match vcp.current & 0xFF { 1 | 0xF1 => "0°".into(), 2 | 0xF3 => "90°".into(), 3 | 0xF2 => "180°".into(), 4 | 0xF0 => "270°".into(), o => format!("0x{o:02X}") },
        Kind::Info if f.code == catalog::USAGE_HOURS => catalog::format_usage_time(vcp.current, catalog::UsageTimeUnit::Hours),
        Kind::Info if f.code == catalog::BATTERY => format!("{}%", vcp.current),
        _ => vcp.current.to_string(),
    };
    r
}

pub fn is_locked_vcp(f: &Feature, vcp: Vcp) -> bool {
    if matches!(f.kind, Kind::Toggle | Kind::Info | Kind::Action) || f.key == "mcu-firmware" { return false; }
    let b254 = |v: u16| (f.mask & 0x00FF != 0 && (v & 0xFF) == 0xFE) || (f.mask & 0xFF00 != 0 && (v >> 8) == 0xFE);
    if f.packed {
        if f.kind == Kind::Continuous && matches!(packed_slider_part(f, vcp).max, 0 | 0xFE) { return true; }
        return b254(vcp.current) || (vcp.current == 0x00FE && vcp.max == 0x00FE && f.choice_for(vcp.current).is_none());
    }
    if f.kind == Kind::Continuous {
        return vcp.max <= 254 && (b254(vcp.current) || b254(vcp.max) || (f.code != catalog::HUE && vcp.max == 0));
    }
    if f.key == "hdr" {
        return b254(vcp.current) || vcp.max == 0 || (b254(vcp.max) && vcp.current == 0);
    }
    if f.code == catalog::GAMMA {
        let (ch, cl, mh, ml) = (vcp.current >> 8, vcp.current & 0xFF, vcp.max >> 8, vcp.max & 0xFF);
        return vcp.max == 0 || ch == 0xFE || mh == 0xFE || (ch == 0 && mh == 0 && (cl == 0xFE || ml == 0xFE));
    }
    if matches!(f.key, "mode" | "input" | "language" | "power" | "rest-reminder" | "pixel-clean-reminder" | "screen-move") {
        return b254(vcp.current);
    }
    b254(vcp.current) || b254(vcp.max)
}

#[inline] fn contains_ascii_ci(h: &[u8], n: &[u8]) -> bool { !n.is_empty() && h.len() >= n.len() && h.windows(n.len()).any(|w| w.eq_ignore_ascii_case(n)) }

#[cfg(test)]
mod tests {
    use super::*;
    use crate::device::mock::MockDdc;

    #[test]
    fn shadow_caches_slider_max_and_invalidates_on_mode_change() {
        let (ddc, log) = MockDdc::new(&[(0x10, 70, 100), (0xDC, 4, 10), (0xEF, 0xB1, 0x0217)], "(model(XG27ACDMS)vcp(10 DC(04 05) EF))");
        let mut m = Monitor::new(Box::new(ddc), "fake".into(), None, Some(Edid { manufacturer: "AUS".into(), name: Some("XG27ACDMS".into()), serial: None }), None);
        m.set_skip_sleeps(true);
        let br = m.feature("brightness").unwrap();
        log.clear();
        for v in ["10", "20", "30"] { m.write(&br, v, false).unwrap(); }
        assert_eq!((log.gets(), log.sets().len()), (vec![0x10], 3));
        m.set_vcp(0xDC, 5).unwrap();
        assert!(m.shadow[0x10].is_none() && m.shadow[0xDC].map(|v| v.current) == Some(5));
    }

    #[test]
    fn undo_snapshot_captures_and_restores_0xfd_toggles_bit_by_bit() {
        // 0xFD has VRR (0x0001), Screen Dimming (0x0008), Pixel Cleaning (0x0010, force),
        // Logo Detection (0x0020), and an unmanaged firmware bit (0x0080).
        let (ddc, _) = MockDdc::new(
            &[(0x10, 50, 100), (0x60, 0x0F, 0x12), (0x62, 40, 100), (0xFD, 0x00A9, 0x00FF), (0xEF, 0xB1, 0x0217)],
            "(model(XG27ACDMS)vcp(10 60(0F 11) 62 FD(0039) EF))",
        );
        let mut m = Monitor::new(Box::new(ddc), "fake".into(), None, Some(Edid { manufacturer: "AUS".into(), name: Some("XG27ACDMS".into()), serial: None }), None);
        m.set_skip_sleeps(true);
        let snap = m.capture_undo_snapshot();
        assert_eq!(snap.get(&0x10), Some(&50));
        assert_eq!(snap.get(&0xFD), Some(&0x00A9)); // PIXEL_CLEANING_BIT not set
        assert!(!snap.contains_key(&0x60) && !snap.contains_key(&0x62)); // input & volume excluded

        // Flip brightness and toggle bits, plus mutate unmanaged bit 0x0080 to 0x0000.
        m.set_vcp(0x10, 80).unwrap();
        m.set_vcp(0xFD, 0x0000).unwrap();
        // Also simulate an unmanaged firmware bit (0x0080) turning on later: bit-by-bit restore must keep it!
        m.set_vcp(0xFD, 0x0080).unwrap();
        m.restore_compare_snapshot(&snap).unwrap();
        assert_eq!(m.get_vcp(0x10).unwrap().current, 50);
        // Managed bits 0x0001 | 0x0008 | 0x0020 restored to 0x0029, unmanaged bit 0x0080 preserved, pixel cleaning 0x0010 stays 0.
        assert_eq!(m.get_vcp(0xFD).unwrap().current, 0x00A9);
    }

    /// Some EDIDs put the brand in the name (the XG27UQ's is "ROG XG27UQ"), which used to give Splendid modes instead of GameVisual.
    #[test]
    fn edid_brand_prefix_does_not_hide_the_product_line() {
        for name in ["XG27UQ", "ROG XG27UQ", "ASUS XG27UQ", "asus  XG27UQ "] {
            let (ddc, log) = MockDdc::new(&[(0x10, 50, 100), (0xDC, 4, 8), (0xEF, 0xB1, 0x0110)], "(vcp(10 DC(01 02 03 04 05 06 07 08) EF))");
            let mut m = Monitor::new(Box::new(ddc), "fake".into(), None, Some(Edid { manufacturer: "AUS".into(), name: Some(name.into()), serial: None }), None);
            m.set_skip_sleeps(true);
            let mode = m.feature("mode").unwrap();
            assert_eq!((m.product_line(), mode.label, m.read(&mode).unwrap().text.as_str()), (ProductLine::Gaming, "GameVisual", "User"), "{name}");
            m.write(&mode, "fps", false).unwrap();
            assert_eq!(log.sets(), vec![(0xDC, 7)], "{name}");
        }
    }
}
