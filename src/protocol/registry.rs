//! Every ASUS monitor, model-name rule and USB accessory the app knows, read from the embedded `assets/monitors.bin`.
//!
//! To change one, edit `data/monitors.json` and run `cargo run --example pack_monitors`. The file is a 16-byte header (magic, format version,
//! schema version, payload length, payload CRC32; little-endian) and the deflated JSON manifest.

use std::cmp::Ordering;
use std::collections::{BTreeMap, HashSet};
use std::io::{Read, Write};
use std::sync::OnceLock;

use flate2::{Compression, read::ZlibDecoder, write::ZlibEncoder};
use serde::{Deserialize, Serialize};

use super::Result;
use super::caps::Capabilities;
use super::catalog::{GAMMA, ProductLine, UsageTimeUnit, bare_model};

pub const MAGIC: [u8; 4] = *b"ASDP";
pub const FORMAT_VERSION: u16 = 1;
pub const SCHEMA_VERSION: u16 = 1;
pub const HEADER_LEN: usize = 16;
/// Far above the real size (about 50 KB), so a damaged header can't ask for gigabytes.
const MAX_PAYLOAD: u32 = 4 << 20;
/// Shorter names ("Dell", "S2") are never matched by how they start.
const MIN_MODEL_LEN: usize = 5;
static EMBEDDED: &[u8] = include_bytes!("../../assets/monitors.bin");

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum Category { Rog, TufGaming, #[serde(rename = "proart")] ProArt, #[serde(rename = "zenscreen")] ZenScreen, Business, Healthcare, Portable }
impl Category { pub const ALL: [Category; 7] = [Self::Rog, Self::TufGaming, Self::ProArt, Self::ZenScreen, Self::Business, Self::Healthcare, Self::Portable]; }

/// Where a profile's facts come from, best first.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum ProfileTrust {
    /// Read from an official ASUS firmware image.
    FirmwareVerified,
    /// Read from a real monitor.
    HardwareReported,
    /// A real ASUS model whose private codes nobody has checked. Only its identity is known.
    #[default] FallbackCatalog,
    /// Not in the catalog: an ASUS monitor known by its maker or by how its name starts.
    UnverifiedFamily,
    /// Not an ASUS monitor: standard MCCS settings only.
    GenericNonAsus,
}
impl ProfileTrust { pub fn is_verified(self) -> bool { matches!(self, Self::FirmwareVerified | Self::HardwareReported) } }

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum ColorTemps { #[default] Kelvin, Warm, #[serde(rename = "proart")] ProArt }
/// Which meaning the private codes have. Informational: the app always decides from a live read.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum VcpLayout { New, Legacy, OldDisplayWidget }
/// Which byte of 0x72 holds the gamma.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum GammaEncoding { HighByte, LowByte }
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum UsbKind { LightBar, Dial }
/// How far firmware support goes. The app never flashes a monitor.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "kebab-case")]
pub enum FirmwareScope { CheckAndDownload, OutOfScope }
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "kebab-case")]
pub enum Calibration { IccOnly, #[serde(rename = "proart-software")] ProArtSoftware, BuiltInColorimeter }
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
pub struct ColorProfile { pub calibration: Calibration, pub dicom: bool }

/// The letter at `index` of the model name marks an OLED: XG27AQ**D**MG.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct OledMark { pub index: usize, pub letters: String }
/// An old-layout crosshair position limit the monitor reports too low: add `add` while one of `crosshairs` is on.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct CrosshairExtra { pub crosshairs: Vec<u16>, pub add: u16 }

fn is_false(b: &bool) -> bool { !b }
fn is_default<T: Default + PartialEq>(v: &T) -> bool { *v == T::default() }

/// A name rule, used for what an exact entry leaves out and for models that have none. The first match wins.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Family {
    #[serde(default, skip_serializing_if = "Option::is_none")] pub prefix: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub contains: Option<String>,
    /// Match even if the EDID names another maker. Nobody has read the AirVision dock's EDID yet.
    #[serde(default, skip_serializing_if = "is_false")] pub any_manufacturer: bool,
    pub category: Category,
    pub product_line: ProductLine,
    pub color_temps: ColorTemps,
    #[serde(default, skip_serializing_if = "is_false")] pub oled: bool,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub oled_mark: Option<OledMark>,
    #[serde(default, skip_serializing_if = "is_false")] pub dock: bool,
    /// Key into [`Manifest::fallback_caps`].
    #[serde(default, skip_serializing_if = "Option::is_none")] pub fallback: Option<String>,
}
impl Family {
    fn matches(&self, name: &str) -> bool {
        self.prefix.as_ref().is_none_or(|p| name.len() >= MIN_MODEL_LEN && name.as_bytes().get(..p.len()).is_some_and(|s| s.eq_ignore_ascii_case(p.as_bytes())))
            && self.contains.as_ref().is_none_or(|c| name.as_bytes().windows(c.len()).any(|w| w.eq_ignore_ascii_case(c.as_bytes())))
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ModelProfile {
    /// As the EDID gives it, without a leading "ASUS" or "ROG".
    pub model: String,
    pub category: Category,
    /// Only where no name rule gives one.
    #[serde(default, skip_serializing_if = "Option::is_none")] pub product_line: Option<ProductLine>,
    #[serde(default, skip_serializing_if = "is_default")] pub trust: ProfileTrust,
    #[serde(default, skip_serializing_if = "is_false")] pub oled: bool,
    #[serde(default, skip_serializing_if = "is_false")] pub self_calibration: bool,
    /// Follows the DICOM Part 14 greyscale curve.
    #[serde(default, skip_serializing_if = "is_false")] pub dicom: bool,
    /// Shows up twice in expanded mode (see [`crate::dedup_mq149cd`]).
    #[serde(default, skip_serializing_if = "is_false")] pub clone_outputs: bool,
    #[serde(default, skip_serializing_if = "is_default")] pub usage_time_unit: UsageTimeUnit,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub vcp_layout: Option<VcpLayout>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub gamma: Option<GammaEncoding>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub crosshair_extra: Option<CrosshairExtra>,
    /// EDID maker and product code ("AUS2704"), for EDIDs that carry no usable name.
    #[serde(default, skip_serializing_if = "Vec::is_empty")] pub edid_codes: Vec<String>,
    /// The firmware `capabilities` comes from.
    #[serde(default, skip_serializing_if = "Option::is_none")] pub firmware: Option<String>,
    /// Key into [`Manifest::fallback_caps`]. Verified models use `capabilities` instead.
    #[serde(default, skip_serializing_if = "Option::is_none")] pub fallback: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub capabilities: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub evidence: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct UsbDeviceProfile { #[serde(with = "hex_id")] pub vid: u16, #[serde(with = "hex_id")] pub pid: u16, pub kind: UsbKind, pub name: String }
mod hex_id {
    use serde::{Deserialize, Deserializer, Serializer, de::Error};
    pub fn serialize<S: Serializer>(v: &u16, s: S) -> Result<S::Ok, S::Error> { s.serialize_str(&format!("{v:04X}")) }
    pub fn deserialize<'de, D: Deserializer<'de>>(d: D) -> Result<u16, D::Error> {
        let s = String::deserialize(d)?;
        super::parse_hex4(&s).ok_or_else(|| D::Error::custom(format!("USB id '{s}' isn't 4 hex digits")))
    }
}
fn parse_hex4(s: &str) -> Option<u16> { (s.len() == 4 && s.bytes().all(|b| b.is_ascii_hexdigit())).then(|| u16::from_str_radix(s, 16).ok()).flatten() }

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Manifest {
    pub schema_version: u16,
    pub sources: Vec<String>,
    /// EDID maker IDs ASUS uses. ACI (Ancor Communications) is on most of its monitors from before about 2018.
    pub manufacturers: Vec<String>,
    pub fallback_caps: BTreeMap<String, String>,
    pub families: Vec<Family>,
    pub usb: Vec<UsbDeviceProfile>,
    pub models: Vec<ModelProfile>,
}

impl Manifest {
    pub fn from_json(text: &str) -> Result<Manifest> { serde_json::from_str(text).map_err(|e| format!("monitor data: {e}")) }

    /// Everything the types can't express.
    fn validate(&self) -> Result<()> {
        if self.schema_version != SCHEMA_VERSION { return Err(format!("monitor data: unsupported schema version {}", self.schema_version)); }
        if self.manufacturers.is_empty() || self.manufacturers.iter().any(|m| m.len() != 3 || !m.bytes().all(|b| b.is_ascii_uppercase())) { return Err("monitor data: bad EDID maker IDs".into()); }
        for (name, caps) in &self.fallback_caps { check_caps(caps).map_err(|e| format!("fallback capabilities '{name}': {e}"))?; }
        let known_fallback = |f: &Option<String>| f.as_ref().is_none_or(|k| self.fallback_caps.contains_key(k));
        for f in &self.families {
            if f.prefix.is_none() && f.contains.is_none() || [&f.prefix, &f.contains].into_iter().flatten().any(|s| s.trim().is_empty()) { return Err("monitor data: a name rule is empty".into()); }
            if f.oled_mark.as_ref().is_some_and(|m| m.letters.is_empty()) || !known_fallback(&f.fallback) { return Err(format!("monitor data: bad name rule {f:?}")); }
        }
        let mut ids = HashSet::new();
        for u in &self.usb {
            if u.vid == 0 || u.pid == 0 || u.name.trim().is_empty() || !ids.insert((u.vid, u.pid)) { return Err(format!("monitor data: bad or repeated USB device {:04X}:{:04X}", u.vid, u.pid)); }
        }
        let (mut names, mut codes) = (HashSet::new(), HashSet::new());
        for m in &self.models {
            let bad = |why: &str| Err(format!("model '{}': {why}", m.model));
            if m.model.len() < MIN_MODEL_LEN || !m.model.is_ascii() || bare_model(&m.model) != m.model { return bad("not a bare model name"); }
            if !names.insert(m.model.to_ascii_uppercase()) { return bad("listed twice"); }
            if m.product_line.is_none() && !self.families.iter().any(|f| f.matches(&m.model)) { return bad("no product line"); }
            if matches!(m.trust, ProfileTrust::UnverifiedFamily | ProfileTrust::GenericNonAsus) { return bad("that trust level is for monitors outside the catalog"); }
            if m.trust.is_verified() && m.evidence.as_ref().is_none_or(|e| e.trim().is_empty()) { return bad("verified without evidence"); }
            if m.trust == ProfileTrust::FirmwareVerified && (m.capabilities.is_none() || m.firmware.is_none()) { return bad("firmware-verified without its capabilities and firmware version"); }
            if !m.trust.is_verified() && (m.capabilities.is_some() || m.vcp_layout.is_some() || m.gamma.is_some() || m.crosshair_extra.is_some()) { return bad("private-code facts need a verified trust level"); }
            if !known_fallback(&m.fallback) { return bad("unknown fallback capabilities"); }
            if m.crosshair_extra.as_ref().is_some_and(|x| x.crosshairs.is_empty() || x.add == 0) { return bad("empty crosshair correction"); }
            for c in &m.edid_codes {
                if !c.is_ascii() || c.len() != 7 || !self.manufacturers.iter().any(|v| *v == c[..3]) || parse_hex4(&c[3..]).is_none() || !codes.insert(c.to_ascii_uppercase()) { return bad(&format!("bad or repeated EDID code '{c}'")); }
            }
            if let Some(raw) = &m.capabilities {
                if let Err(e) = check_caps(raw) { return bad(&e); }
                let seen = match Capabilities::parse(raw).values(GAMMA) {
                    Some(v) if !v.is_empty() => Some(if v.iter().all(|&g| g <= 0xFF) { GammaEncoding::LowByte } else { GammaEncoding::HighByte }),
                    _ => None,
                };
                if seen != m.gamma { return bad("gamma encoding doesn't match its capabilities"); }
            }
        }
        Ok(())
    }
}

/// `Capabilities::parse` skips what it can't read, which is right for a live monitor but would hide a typo in our own data.
fn check_caps(raw: &str) -> Result<()> {
    let err = |what: &str| Err(format!("capabilities: {what}"));
    let Some((_, rest)) = raw.split_once("vcp(") else { return err("no vcp section") };
    let (mut depth, mut token) = (1, String::new());
    for c in rest.chars() {
        if c.is_ascii_hexdigit() { token.push(c); continue; }
        if !token.is_empty() {
            if !(token.len() == 2 || depth == 2 && token.len() == 4) { return err(&format!("malformed VCP code or value '{token}'")); }
            token.clear();
        }
        match c {
            '(' if depth == 1 => depth = 2,
            ')' if depth == 2 => depth = 1,
            ')' => { return if Capabilities::parse(raw).has(0x10) { Ok(()) } else { err("no brightness") }; }
            c if c.is_ascii_whitespace() => {}
            c => return err(&format!("unexpected '{c}'")),
        }
    }
    err("vcp section isn't closed")
}

fn cmp_ci(a: &str, b: &str) -> Ordering { a.bytes().map(|c| c.to_ascii_uppercase()).cmp(b.bytes().map(|c| c.to_ascii_uppercase())) }

#[derive(Debug)]
pub struct MonitorRegistry { manifest: Manifest, /** Model indices sorted by name. */ by_name: Vec<usize> }

impl MonitorRegistry {
    pub fn global() -> &'static MonitorRegistry {
        static REGISTRY: OnceLock<MonitorRegistry> = OnceLock::new();
        REGISTRY.get_or_init(|| Self::from_bytes(EMBEDDED).expect("the embedded monitor data is valid (tests/monitor_registry.rs)"))
    }
    pub fn embedded_bytes() -> &'static [u8] { EMBEDDED }

    pub fn from_manifest(manifest: Manifest) -> Result<MonitorRegistry> {
        manifest.validate()?;
        let mut by_name: Vec<usize> = (0..manifest.models.len()).collect();
        by_name.sort_by(|&a, &b| cmp_ci(&manifest.models[a].model, &manifest.models[b].model));
        Ok(MonitorRegistry { manifest, by_name })
    }

    pub fn from_bytes(data: &[u8]) -> Result<MonitorRegistry> {
        let Some((header, body)) = data.split_first_chunk::<HEADER_LEN>() else { return Err("monitor data: too short".into()) };
        let u16_at = |i: usize| u16::from_le_bytes([header[i], header[i + 1]]);
        let u32_at = |i: usize| u32::from_le_bytes([header[i], header[i + 1], header[i + 2], header[i + 3]]);
        if header[..4] != MAGIC { return Err("monitor data: wrong file type".into()); }
        if u16_at(4) != FORMAT_VERSION { return Err(format!("monitor data: unsupported format version {}", u16_at(4))); }
        if u16_at(6) != SCHEMA_VERSION { return Err(format!("monitor data: unsupported schema version {}", u16_at(6))); }
        let (len, crc) = (u32_at(8), u32_at(12));
        if len > MAX_PAYLOAD { return Err(format!("monitor data: {len} bytes is over the limit")); }
        let mut payload = Vec::with_capacity(len as usize);
        // One byte more than promised is enough to notice a stream that goes on.
        ZlibDecoder::new(body).take(u64::from(len) + 1).read_to_end(&mut payload).map_err(|e| format!("monitor data: {e}"))?;
        if payload.len() != len as usize { return Err("monitor data: wrong length".into()); }
        if crc32fast::hash(&payload) != crc { return Err("monitor data: checksum mismatch".into()); }
        Self::from_manifest(serde_json::from_slice(&payload).map_err(|e| format!("monitor data: {e}"))?)
    }

    pub fn encode_bytes(manifest: &Manifest) -> Result<Vec<u8>> {
        manifest.validate()?;
        let payload = serde_json::to_vec(manifest).map_err(|e| format!("monitor data: {e}"))?;
        let len = u32::try_from(payload.len()).ok().filter(|&l| l <= MAX_PAYLOAD).ok_or("monitor data: too large")?;
        let mut out = MAGIC.to_vec();
        for v in [FORMAT_VERSION, SCHEMA_VERSION] { out.extend(v.to_le_bytes()); }
        for v in [len, crc32fast::hash(&payload)] { out.extend(v.to_le_bytes()); }
        let mut z = ZlibEncoder::new(out, Compression::best());
        z.write_all(&payload).and_then(|()| z.finish()).map_err(|e| format!("monitor data: {e}"))
    }

    pub fn manifest(&self) -> &Manifest { &self.manifest }
    pub fn models(&self) -> &[ModelProfile] { &self.manifest.models }
    pub fn is_asus_manufacturer(&self, id: &str) -> bool { self.manifest.manufacturers.iter().any(|m| m.eq_ignore_ascii_case(id)) }

    /// The profile for a monitor: its exact entry, else the first name rule that fits, else just "ASUS" or "not ASUS".
    /// `manufacturer` is the EDID maker ID. Without one the name alone decides.
    pub fn match_monitor(&self, manufacturer: Option<&str>, name: &str) -> ProfileMatch<'_> {
        let (bare, asus) = (bare_model(name), manufacturer.map(|m| self.is_asus_manufacturer(m)));
        let model = (asus != Some(false)).then(|| self.by_name.binary_search_by(|&i| cmp_ci(&self.manifest.models[i].model, bare)).ok().map(|p| &self.manifest.models[self.by_name[p]])).flatten();
        let mut families = self.manifest.families.iter().filter(|f| (asus != Some(false) || f.any_manufacturer) && f.matches(bare));
        let family = families.clone().next();
        let trust = match (model, family) {
            (Some(m), _) => m.trust,
            (None, None) if asus != Some(true) => ProfileTrust::GenericNonAsus,
            _ => ProfileTrust::UnverifiedFamily,
        };
        let key = model.and_then(|m| m.fallback.as_ref()).or_else(|| family.and_then(|f| f.fallback.as_ref()));
        ProfileMatch { model, trust, family, fallback: key.map(|k| self.manifest.fallback_caps[k].as_str()),
            oled: model.map_or_else(|| families.any(|f| f.oled || f.oled_mark.as_ref().is_some_and(|m| bare.as_bytes().get(m.index).is_some_and(|b| m.letters.as_bytes().contains(&b.to_ascii_uppercase())))), |m| m.oled) }
    }
    pub fn match_model(&self, name: &str) -> ProfileMatch<'_> { self.match_monitor(None, name) }
    /// The model an EDID maker and product code belong to.
    pub fn model_by_edid_code(&self, manufacturer: &str, product: u16) -> Option<&ModelProfile> {
        let code = format!("{manufacturer}{product:04X}");
        self.models().iter().find(|m| m.edid_codes.iter().any(|c| c.eq_ignore_ascii_case(&code)))
    }
    pub fn match_usb(&self, vid: u16, pid: u16) -> Option<&UsbDeviceProfile> { self.manifest.usb.iter().find(|u| (u.vid, u.pid) == (vid, pid)) }
    pub fn usb_of(&self, kind: UsbKind) -> impl Iterator<Item = &UsbDeviceProfile> { self.manifest.usb.iter().filter(move |u| u.kind == kind) }
}

/// What the registry knows about one monitor.
#[derive(Debug, Clone, Copy)]
pub struct ProfileMatch<'a> { pub model: Option<&'a ModelProfile>, pub family: Option<&'a Family>, pub trust: ProfileTrust, oled: bool, fallback: Option<&'a str> }

impl<'a> ProfileMatch<'a> {
    pub fn is_verified(&self) -> bool { self.trust.is_verified() }
    pub fn is_asus(&self) -> bool { self.trust != ProfileTrust::GenericNonAsus }
    pub fn category(&self) -> Option<Category> { self.model.map(|m| m.category).or(self.family.map(|f| f.category)) }
    pub fn product_line(&self) -> ProductLine { self.model.and_then(|m| m.product_line).or(self.family.map(|f| f.product_line)).unwrap_or(ProductLine::Unknown) }
    pub fn color_temps(&self) -> ColorTemps { self.family.map_or(ColorTemps::default(), |f| f.color_temps) }
    pub fn is_oled(&self) -> bool { self.oled }
    pub fn is_dock(&self) -> bool { self.family.is_some_and(|f| f.dock) }
    pub fn is_self_calibration(&self) -> bool { self.model.is_some_and(|m| m.self_calibration) }
    pub fn has_clone_outputs(&self) -> bool { self.model.is_some_and(|m| m.clone_outputs) }
    pub fn usage_time_unit(&self) -> UsageTimeUnit { self.model.map_or(UsageTimeUnit::Hours, |m| m.usage_time_unit) }
    pub fn crosshair_extra(&self, crosshair: u16) -> u16 { self.model.and_then(|m| m.crosshair_extra.as_ref()).filter(|x| x.crosshairs.contains(&crosshair)).map_or(0, |x| x.add) }
    pub fn evidence(&self) -> Option<&'a str> { self.model.and_then(|m| m.evidence.as_deref()) }
    pub fn color_profile(&self) -> ColorProfile {
        let calibration = if self.is_self_calibration() { Calibration::BuiltInColorimeter } else if self.product_line() == ProductLine::ProArt { Calibration::ProArtSoftware } else { Calibration::IccOnly };
        ColorProfile { calibration, dicom: self.model.is_some_and(|m| m.dicom) }
    }
    pub fn firmware_scope(&self) -> FirmwareScope { if self.is_asus() { FirmwareScope::CheckAndDownload } else { FirmwareScope::OutOfScope } }

    /// Capabilities to assume for this model when nothing better is known: its firmware's own, else the ones DisplayWidget Center falls back to.
    pub fn fallback_caps(&self) -> Option<&'a str> {
        if self.trust == ProfileTrust::FirmwareVerified { self.model.and_then(|m| m.capabilities.as_deref()) } else { self.fallback }
    }
    /// Capabilities to use when this monitor won't give its own: also those read from another unit of the same model. Not on the old
    /// DisplayWidget layout: there the capabilities decide what the private codes mean, so only a live read counts.
    pub fn stand_in_caps(&self) -> Option<&'a str> {
        self.fallback_caps().or_else(|| self.model.filter(|m| m.trust.is_verified() && m.vcp_layout != Some(VcpLayout::OldDisplayWidget)).and_then(|m| m.capabilities.as_deref()))
    }
}
