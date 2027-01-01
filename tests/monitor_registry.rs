//! The embedded monitor registry: file format, data rules, matching, and how monitors behave at each trust level.

use std::collections::{BTreeMap, HashMap};
use std::fs;
use std::path::Path;
use std::sync::{Arc, Mutex};

use asusdisplay::protocol::caps::{self, Capabilities};
use asusdisplay::protocol::catalog::{self, Kind, UsageTimeUnit, is_private};
use asusdisplay::protocol::registry::{Calibration, FORMAT_VERSION, FirmwareScope, GammaEncoding, HEADER_LEN, MAGIC, Manifest, SCHEMA_VERSION, UsbKind, VcpLayout};
use asusdisplay::{Category, Ddc, Edid, Monitor, MonitorRegistry, ProductLine, ProfileTrust, Vcp, firmware, profiles};

fn repo(rel: &str) -> String { fs::read_to_string(Path::new(env!("CARGO_MANIFEST_DIR")).join(rel)).unwrap() }
fn manifest() -> Manifest { MonitorRegistry::global().manifest().clone() }

// ---- File format ----

#[test]
fn embedded_asset_matches_the_json_source() {
    let (json, bytes) = (repo("data/monitors.json"), MonitorRegistry::embedded_bytes());
    assert!(!json.contains('\r'), "data/monitors.json must use LF");
    let source = Manifest::from_json(&json).unwrap();
    let why = "assets/monitors.bin is out of date: cargo run --example pack_monitors";
    assert_eq!(MonitorRegistry::from_bytes(bytes).unwrap().manifest(), &source, "{why}");
    // The header holds the payload's length and checksum. The deflated bytes may differ between flate2 backends, the payload can't.
    let packed = MonitorRegistry::encode_bytes(&source).unwrap();
    assert_eq!(packed[..HEADER_LEN], bytes[..HEADER_LEN], "{why}");
    assert_eq!(packed, MonitorRegistry::encode_bytes(&source).unwrap(), "packing isn't repeatable");
    assert_eq!((&bytes[..4], &bytes[4..6], &bytes[6..8]), (&MAGIC[..], &FORMAT_VERSION.to_le_bytes()[..], &SCHEMA_VERSION.to_le_bytes()[..]));
    assert!(bytes.len() < json.len() / 3, "{} bytes isn't compressed", bytes.len());
}

#[test]
fn damaged_files_are_rejected() {
    let good = MonitorRegistry::embedded_bytes().to_vec();
    let with = |at: usize, v: &[u8]| { let mut b = good.clone(); b[at..at + v.len()].copy_from_slice(v); b };
    let len = u32::from_le_bytes(good[8..12].try_into().unwrap());
    let flip = |at: usize| with(at, &[good[at] ^ 0xFF]);
    for (bytes, want) in [
        (Vec::new(), "too short"), (good[..HEADER_LEN - 1].to_vec(), "too short"), (with(0, b"MZ\0\0"), "wrong file type"),
        (with(4, &2u16.to_le_bytes()), "format version 2"), (with(6, &2u16.to_le_bytes()), "schema version 2"),
        (with(8, &u32::MAX.to_le_bytes()), "over the limit"), (with(8, &(len - 1).to_le_bytes()), "wrong length"), (with(8, &(len + 1).to_le_bytes()), "wrong length"),
        (flip(12), "checksum mismatch"),
    ] {
        let err = MonitorRegistry::from_bytes(&bytes).unwrap_err();
        assert!(err.contains(want), "{want:?} not in {err:?}");
    }
    // Wherever the stream is cut or changed, it must fail. Which check notices depends on where.
    for cut in [HEADER_LEN, HEADER_LEN + 1, good.len() / 2, good.len() - 1] { assert!(MonitorRegistry::from_bytes(&good[..cut]).is_err(), "cut at {cut}"); }
    for at in (HEADER_LEN..good.len()).step_by(97) { assert!(MonitorRegistry::from_bytes(&flip(at)).is_err(), "flipped byte {at}"); }
}

#[test]
fn bad_data_is_rejected_even_with_a_correct_checksum() {
    fn model<'a>(m: &'a mut Manifest, name: &str) -> &'a mut asusdisplay::protocol::registry::ModelProfile { m.models.iter_mut().find(|p| p.model == name).unwrap() }
    type Break = fn(&mut Manifest);
    let cases: [(&str, Break); 17] = [
        ("listed twice", |m| { let mut p = m.models[0].clone(); p.model = p.model.to_ascii_lowercase(); m.models.push(p); }),
        ("not a bare model name", |m| m.models[0].model = "ROG PG248Q".into()),
        ("not a bare model name", |m| m.models[0].model = String::new()),
        ("no product line", |m| m.models[0].model = "QQ270".into()),
        ("outside the catalog", |m| m.models[0].trust = ProfileTrust::GenericNonAsus),
        ("without evidence", |m| model(m, "XG27ACS").evidence = Some(" ".into())),
        ("without its capabilities", |m| model(m, "PG32UCDM").capabilities = None),
        ("need a verified trust level", |m| model(m, "XG27ACS").trust = ProfileTrust::FallbackCatalog),
        ("malformed VCP code or value 'ABC'", |m| model(m, "XG27ACS").capabilities = Some("(vcp(10 ABC))".into())),
        ("unexpected 'Z'", |m| model(m, "XG27ACS").capabilities = Some("(vcp(10 ZZ))".into())),
        ("isn't closed", |m| model(m, "XG27ACS").capabilities = Some("(vcp(10 12(01)".into())),
        ("gamma encoding", |m| model(m, "XG27ACS").gamma = Some(GammaEncoding::HighByte)),
        ("bad or repeated EDID code", |m| { let c = model(m, "VG27AQL1A").edid_codes.clone(); m.models[0].edid_codes = c; }),
        ("bad or repeated USB device", |m| { let u = m.usb[0].clone(); m.usb.push(u); }),
        ("bad or repeated USB device", |m| m.usb[0].vid = 0),
        ("name rule is empty", |m| m.families[1].prefix = Some(String::new())),
        ("unknown fallback", |m| m.models[0].fallback = Some("nope".into())),
    ];
    for (want, change) in cases {
        let mut m = manifest();
        change(&mut m);
        let err = MonitorRegistry::from_manifest(m.clone()).unwrap_err();
        assert!(err.contains(want), "{want:?} not in {err:?}");
        assert!(MonitorRegistry::encode_bytes(&m).is_err(), "packed anyway: {want}");
    }
    // Spelling mistakes in the JSON don't pass silently either.
    let json = repo("data/monitors.json");
    for (from, to) in [(r#""category": "rog""#, r#""category": "rgo""#), (r#""trust": "firmware-verified""#, r#""trust": "verified""#), (r#""vcp_layout": "new""#, r#""vcp_layout": "newer""#), (r#""gamma": "low-byte""#, r#""gamma": "low""#),
        (r#""color_temps": "warm""#, r#""color_temps": "hot""#), (r#""product_line": "Gaming""#, r#""product_line": "Games""#), (r#""pid": "1AC8""#, r#""pid": "1AC""#), (r#""oled": true"#, r#""olde": true"#)] {
        assert!(json.contains(from), "{from}");
        assert!(Manifest::from_json(&json.replacen(from, to, 1)).is_err(), "{to}");
    }
}

// ---- Catalog ----

#[test]
fn catalog_covers_every_category() {
    let models = MonitorRegistry::global().models();
    let mut by_category: BTreeMap<Category, usize> = BTreeMap::new();
    for m in models { *by_category.entry(m.category).or_default() += 1; }
    println!("{} models: {by_category:?}", models.len());
    assert!(models.len() >= 214, "{}", models.len());
    // ZenScreen Touch, Go, Duo and Fold count as Portable, so the two are checked together against the 22 + 23 asked for.
    for (c, min) in [(Category::Rog, 80), (Category::TufGaming, 52), (Category::ProArt, 31), (Category::ZenScreen, 22), (Category::Business, 33), (Category::Healthcare, 6), (Category::Portable, 16)] { assert!(by_category[&c] >= min, "{c:?}: {}", by_category[&c]); }
    assert!(by_category[&Category::ZenScreen] + by_category[&Category::Portable] >= 45);
    assert_eq!(by_category.len(), Category::ALL.len());
    for name in "PG27UQ PG32UCWM PG39WCDM XG27UCS XG27UCG VG27AQ VG27AQ3A VG279QM VG259QM VG34VQL3A PA279CRV PA278QV PA32UCX PA32KCX PQ22UC MB16AC MB16QHG MB249C MQ13AH MQ16AHE MQ17QH MQ149CD BE24EQK BE279QFK VA24EHE VY279HE VZ27EHF VU279CFE VT229H HA3281A HA2741A HA2441A MH3281A MH2741A MH2441A XG16AHP XG17AHPE".split(' ') {
        assert!(MonitorRegistry::global().match_model(name).model.is_some(), "{name}");
    }
}

#[test]
fn trust_levels_follow_the_evidence() {
    let r = MonitorRegistry::global();
    let of = |t| { let mut v: Vec<_> = r.models().iter().filter(|m| m.trust == t).map(|m| m.model.as_str()).collect(); v.sort(); v };
    assert_eq!(of(ProfileTrust::FirmwareVerified), ["PG32UCDM", "PG32UCWM", "XG27ACDNG", "XG27AQDMG"]);
    assert_eq!(of(ProfileTrust::HardwareReported), ["PA32QCV", "PG39WCDM", "VG27AQL1A", "XG27ACDMS", "XG27ACS", "XG27AQDMES", "XG27UQ"]);
    let caps = |m: &str| Capabilities::parse(r.match_model(m).model.unwrap().capabilities.as_deref().unwrap());
    let to = |last: u16| [0].into_iter().chain(7..=last).collect::<Vec<u16>>();
    // Crosshairs, ROG system switches and OLED toggles as each monitor lists them.
    for (m, crosshairs, fc, fd) in [("PG32UCWM", to(15), 0x089F, 0x6979), ("PG32UCDM", to(12), 0x0C9F, 0x7879), ("XG27ACDNG", to(12), 0x019F, 0x0079), ("XG27ACDMS", to(15), 0x0C1F, 0x7879), ("XG27ACS", to(12), 0x001F, 0x0003)] {
        let c = caps(m);
        assert_eq!((c.values(0xE3).unwrap(), c.values(0xFC).unwrap(), c.values(0xFD).unwrap()), (&crosshairs[..], &[fc][..], &[fd][..]), "{m}");
    }
    assert_eq!((caps("XG27AQDMG").values(0xE3).unwrap().len(), caps("XG27AQDMG").values(0xFD)), (13, Some(&[0x00F9][..])));
    assert_eq!(caps("VG27AQL1A").values(0xE3), Some(&[0, 1, 2, 3, 4, 5, 6][..]));
    assert_eq!(caps("PG32UCWM").values(0xED), Some(&[0x0500, 0x0A00, 0x0F00, 0, 1, 2, 3, 0xFF][..]));
    assert!(caps("PG32UCDM").values(0xDD).is_some() && !catalog::all("PG32UCDM").iter().any(|f| f.code == 0xDD), "0xDD is factory calibration: no setting may use it");
    for (m, gamma, layout) in [("PG32UCWM", Some(GammaEncoding::HighByte), VcpLayout::New), ("PG32UCDM", None, VcpLayout::New), ("XG27ACS", Some(GammaEncoding::LowByte), VcpLayout::New), ("XG27UQ", Some(GammaEncoding::LowByte), VcpLayout::OldDisplayWidget), ("PG39WCDM", Some(GammaEncoding::LowByte), VcpLayout::New), ("VG27AQL1A", None, VcpLayout::Legacy)] {
        let p = r.match_model(m).model.unwrap();
        assert_eq!((p.gamma, p.vcp_layout), (gamma, Some(layout)), "{m}");
    }
}

// ---- Matching ----

#[test]
fn edid_names_match_exactly() {
    let r = MonitorRegistry::global();
    for (name, want) in [("ROG XG27UQ", "XG27UQ"), ("ASUS VG27AQL1A", "VG27AQL1A"), ("rog xg27uq", "XG27UQ"), ("  asus  Pa32Qcv ", "PA32QCV"), ("XG27ACS\t", "XG27ACS")] {
        for maker in [Some("AUS"), Some("ACI"), Some("aus"), None] { assert_eq!(r.match_monitor(maker, name).model.map(|m| m.model.as_str()), Some(want), "{maker:?} {name:?}"); }
    }
    // A different model that only starts the same isn't the same monitor.
    for near in ["XG27UQR", "XG27AC", "XG27ACSX"] { assert_ne!(r.match_model(near).model.map(|m| m.model.as_str()), Some("XG27UQ")); assert!(!r.match_model(near).is_verified(), "{near}"); }
}

fn edid(maker: [u8; 3], product: u16, name: Option<&str>) -> Edid {
    let mut d = [0u8; 128];
    d[..8].copy_from_slice(&[0, 255, 255, 255, 255, 255, 255, 0]);
    d[8..10].copy_from_slice(&maker.iter().fold(0u16, |a, c| a << 5 | u16::from(c - b'@')).to_be_bytes());
    d[10..12].copy_from_slice(&product.to_le_bytes());
    if let Some(n) = name { d[57] = 0xFC; d[59..72].fill(b' '); d[59..59 + n.len()].copy_from_slice(n.as_bytes()); d[59 + n.len()] = b'\n'; }
    Edid::parse(&d).unwrap()
}

#[test]
fn product_code_names_a_monitor_whose_edid_does_not() {
    for name in [None, Some("ROG"), Some("ASUS"), Some("")] { assert_eq!(edid(*b"AUS", 0x272A, name).name.as_deref(), Some("XG27UQ"), "{name:?}"); }
    // A real name always wins, and another maker's code 272A, or one two models share (AUS2703), means nothing.
    assert_eq!(edid(*b"AUS", 0x272A, Some("PA278QV")).name.as_deref(), Some("PA278QV"));
    assert_eq!((edid(*b"DEL", 0x272A, None).name, edid(*b"AUS", 0x2703, None).name), (None, None));
}

#[test]
fn usb_accessories_match_by_id() {
    let r = MonitorRegistry::global();
    for (pid, kind) in [(0x1AC8, UsbKind::LightBar), (0x1CE0, UsbKind::Dial)] {
        assert_eq!(r.match_usb(0x0B05, pid).unwrap().kind, kind);
        assert_eq!(r.usb_of(kind).map(|u| (u.vid, u.pid)).collect::<Vec<_>>(), [(0x0B05, pid)]);
    }
    assert!(r.match_usb(0x0B05, 0x1AC9).is_none() && r.match_usb(0x1234, 0x1AC8).is_none());
    // On Linux a device only opens if the udev rule lists it.
    let rules = repo("linux/60-asusdisplay-i2c.rules");
    for u in &r.manifest().usb { assert!(rules.contains(&format!(r#"ATTRS{{idVendor}}=="{:04x}", ATTRS{{idProduct}}=="{:04x}""#, u.vid, u.pid)), "{}", u.name); }
}

#[test]
fn unknown_monitors_fall_back_by_name_then_maker() {
    let r = MonitorRegistry::global();
    let of = |maker, name| { let p = r.match_monitor(maker, name); (p.trust, p.category(), p.product_line(), p.is_verified()) };
    use ProfileTrust::{FallbackCatalog, GenericNonAsus, UnverifiedFamily};
    assert_eq!(of(Some("AUS"), "XG27NEW99"), (UnverifiedFamily, Some(Category::Rog), ProductLine::Gaming, false));
    assert_eq!(of(Some("AUS"), "QQ99NEW"), (UnverifiedFamily, None, ProductLine::Unknown, false));
    assert_eq!(of(Some("AUS"), "XG27UCS"), (FallbackCatalog, Some(Category::Rog), ProductLine::Gaming, false));
    assert_eq!(of(Some("DEL"), "U2723QE"), (GenericNonAsus, None, ProductLine::Unknown, false));
    // ViewSonic has its own VX, VA and VP models, and an ASUS name on another maker's EDID proves nothing.
    for (maker, name) in [("VSC", "VX2758"), ("VSC", "VP2468"), ("ACR", "XG270HU"), ("XYZ", "XG27ACDMS")] { assert_eq!(of(Some(maker), name).0, GenericNonAsus, "{maker} {name}"); }
    assert_eq!((r.match_monitor(Some("DEL"), "U2723QE").firmware_scope(), r.match_monitor(Some("AUS"), "XG27UCS").firmware_scope()), (FirmwareScope::OutOfScope, FirmwareScope::CheckAndDownload));
    let color = |m| { let c = r.match_model(m).color_profile(); (c.calibration, c.dicom) };
    assert_eq!([color("HA3281A"), color("HA2441A"), color("PA32UCXR"), color("PA279CRV"), color("XG27ACS")],
        [(Calibration::BuiltInColorimeter, true), (Calibration::IccOnly, true), (Calibration::BuiltInColorimeter, false), (Calibration::ProArtSoftware, false), (Calibration::IccOnly, false)]);
}

/// The rules that used to be written in Rust, kept here to prove the data gives the same answers.
mod old_rules {
    use super::*;
    fn bare(m: &str) -> String { let m = m.trim(); let m = match m.split_once(' ') { Some((p, r)) if p.eq_ignore_ascii_case("ASUS") || p.eq_ignore_ascii_case("ROG") => r.trim_start(), _ => m }; m.to_ascii_uppercase() }
    pub fn dock(m: &str) -> bool { bare(m).contains("_D") }
    pub fn line(m: &str) -> ProductLine {
        let m = bare(m);
        // The one change here: ASUS's app checks "_D" before the length, so its R1_D dock is a gaming display. The Rust rule had them swapped.
        if m.contains("_D") { return ProductLine::Gaming; }
        if m.len() < 5 { return ProductLine::Unknown; }
        match &m[..2] { "VG" | "PG" | "XG" => ProductLine::Gaming, "VX" | "VP" | "VY" | "VZ" | "VU" | "VA" | "VT" | "BE" => ProductLine::MainStream, "MB" | "MQ" => ProductLine::Portable, "PA" | "PQ" => ProductLine::ProArt, _ => ProductLine::Unknown }
    }
    pub fn oled(m: &str) -> bool { let m = bare(m); m.contains("MQ") || (["VG", "PG", "XG"].iter().any(|p| m.starts_with(p)) && matches!(m.as_bytes().get(6), Some(b'D' | b'W'))) }
    pub fn self_calibration(m: &str) -> bool { ["PA32DC", "PA24US", "PA32UCXR", "PA32UCE", "PA27UCGE"].contains(&bare(m).as_str()) }
    pub fn color_temps(m: &str) -> usize { if line(m) == ProductLine::ProArt { 8 } else if ["VX", "VP", "VY", "VZ", "VU", "VA", "VT", "VG", "BE", "MB"].iter().any(|p| bare(m).starts_with(p)) { 4 } else { 12 } }
    pub fn fallback_key(m: &str) -> Option<&'static str> { match bare(m).as_str() { "PG49WCD" => Some("pg49wcd"), "PG34WCDM" => Some("pg34wcdm"), b if line(m) == ProductLine::ProArt => Some(if b.contains('V') { "proart-v" } else { "proart" }), _ => None } }
}

#[test]
fn data_gives_the_answers_the_hardcoded_rules_gave() {
    let r = MonitorRegistry::global();
    // What changed on purpose: OLED panels the name rule can't see, and healthcare models, which had no product line.
    let now_oled = ["PG42UQ", "PG48UQ", "PA279CDV", "PA27DCE", "PA27UCDMR", "PA27UCDV", "PA27USD", "PA329CDV", "PA32DC", "PA32UCDM", "PA32UCDMR", "PA32USD", "PQ22UC", "HA3281A", "MH3281A", "AirVision M1"];
    let healthcare = ["HA2441A", "HA2741A", "HA3281A", "MH2441A", "MH2741A", "MH3281A"];
    let built_in_colorimeter = ["HA3281A", "MH3281A"];
    let own_firmware = ["PG32UCDM", "PG32UCWM", "XG27ACDNG", "XG27AQDMG"];
    let outside = ["R1_D", "XG27ACDMS_D", "XG27NEW99", "VG99ZZDZ", "PA99XX", "PA99VX", "PQ99VX", "MQ99XX", "BE999", "PB278Q", "Dell", "U2723QE", "S2", "", "asus  XG27UQ ", "ROG PG49WCD"];
    for m in r.models().iter().map(|m| m.model.as_str()).chain(outside) {
        assert_eq!(catalog::is_dock(m), old_rules::dock(m), "dock {m:?}");
        assert_eq!(catalog::is_oled(m), old_rules::oled(m) || now_oled.contains(&m), "oled {m:?}");
        assert_eq!(catalog::is_self_calibration(m), old_rules::self_calibration(m) || built_in_colorimeter.contains(&m), "self-calibration {m:?}");
        assert_eq!(ProductLine::from_model(m), if healthcare.contains(&m) { ProductLine::Healthcare } else { old_rules::line(m) }, "product line {m:?}");
        assert_eq!(catalog::usage_time_unit(m), if m == "PA32QCV" { UsageTimeUnit::Minutes } else { UsageTimeUnit::Hours }, "usage time {m:?}");
        // Measured on the XG27UQ only. The old rule was "contains XG27UQ", which also took in the XG27UQR and XG27UQDMS.
        for c in 0..=12 { assert_eq!(catalog::old_crosshair_extra(m, c), if m.trim().ends_with("XG27UQ") && matches!(c, 1 | 2) { 52 } else { 0 }, "crosshair {c} {m:?}"); }
        let feats = catalog::all(m);
        assert_eq!(feats.iter().find(|f| f.key == "color-temp").unwrap().choices.len(), old_rules::color_temps(m), "color temperatures {m:?}");
        if !own_firmware.contains(&m) { assert_eq!(caps::fallback(m), old_rules::fallback_key(m).map(|k| r.manifest().fallback_caps[k].as_str()), "fallback {m:?}"); }
    }
    for m in own_firmware { assert_eq!(caps::fallback(m), r.match_model(m).model.unwrap().capabilities.as_deref(), "{m}"); }
}

// ---- Behaviour on a monitor ----

type Writes = Arc<Mutex<Vec<(u8, u16)>>>;
struct FakeDdc { values: HashMap<u8, Vcp>, caps: Option<String>, writes: Writes }
impl Ddc for FakeDdc {
    fn get(&mut self, code: u8) -> asusdisplay::Result<Vcp> { Ok(self.values.get(&code).copied().unwrap_or(Vcp { current: 1, max: 100 })) }
    fn set(&mut self, code: u8, value: u16) -> asusdisplay::Result<()> { self.writes.lock().unwrap().push((code, value)); Ok(()) }
    fn capabilities(&mut self) -> asusdisplay::Result<String> { self.caps.clone().ok_or_else(|| "no capabilities".into()) }
}
/// A monitor that answers every code, with the ASUS vendor ID in 0xEF.
fn monitor(maker: &str, name: &str, caps: Option<&str>) -> (Monitor, Writes) {
    let writes = Writes::default();
    let ddc = FakeDdc { values: HashMap::from([(0xEF, Vcp { current: 0xB1, max: 0x0207 })]), caps: caps.map(Into::into), writes: writes.clone() };
    let mut m = Monitor::new(Box::new(ddc), "fake".into(), None, Some(Edid { manufacturer: maker.into(), name: Some(name.into()), serial: None }), None);
    m.set_skip_sleeps(true);
    (m, writes)
}
fn offered_private(m: &mut Monitor) -> Vec<&'static str> { m.features(false).iter().filter(|f| is_private(f.code) && f.kind != Kind::Info).map(|f| f.key).collect() }

#[test]
fn unverified_monitors_need_their_own_capabilities_before_anything_private() {
    for name in ["XG27UCS", "XG27NEW99", "VG27AQ3A", "VA24EHE", "MB16AC", "HA3281A", "PA99XX", "PQ99VX", "XG99_D", "QQ99NEW"] {
        let (mut m, writes) = monitor("AUS", name, None);
        assert!(!m.profile_match().is_verified(), "{name}");
        assert_eq!(offered_private(&mut m), [""; 0], "{name}");
        assert!(m.features(false).iter().any(|f| f.key == "brightness"), "{name}: standard settings stay");
        for f in m.features(true).into_iter().filter(|f| is_private(f.code) && f.kind != Kind::Info) {
            let input = f.choices.first().map_or("1", |c| c.name.as_ref()).to_string();
            assert!(m.write(&f, &input, false).is_err(), "{name} {}", f.key);
        }
        // --force still sends it.
        let f = m.feature("blue-light").unwrap();
        m.write(&f, "2", true).unwrap();
        assert_eq!(std::mem::take(&mut *writes.lock().unwrap()), [(0xE6, 2)], "{name}");
        // A saved profile brings its standard settings only.
        let p: profiles::MonitorProfile = serde_json::from_str(r#"{"name":"p","model":"XG27ACDMS","vcp_values":{"0x10":40,"0xDC":5,"0xE3":7,"0xE5":2,"0xFD":1}}"#).unwrap();
        profiles::apply_profile(&mut m, &p).unwrap();
        assert_eq!(*writes.lock().unwrap(), [(0x10, 40)], "{name}");

        // Its own list is enough, whatever the registry knows.
        let (mut m, writes) = monitor("AUS", name, Some("(vcp(10 DC(01 02 04) E6 EF))"));
        assert!(offered_private(&mut m).contains(&"blue-light"), "{name}");
        let f = m.feature("blue-light").unwrap();
        m.write(&f, "2", false).unwrap();
        assert_eq!(*writes.lock().unwrap(), [(0xE6, 2)], "{name}");
    }
}

#[test]
fn verified_monitors_keep_their_known_settings_without_live_capabilities() {
    for name in ["PG32UCWM", "PG32UCDM", "XG27ACDNG", "XG27AQDMG", "XG27ACS", "XG27ACDMS", "XG27AQDMES", "PG39WCDM"] {
        let (mut m, writes) = monitor("AUS", name, None);
        let known = m.profile_match().model.unwrap().capabilities.clone().unwrap();
        assert_eq!(m.capabilities().unwrap().raw, known, "{name}");
        assert!(offered_private(&mut m).contains(&"crosshair"), "{name}");
        let f = m.feature("crosshair").unwrap();
        m.write(&f, "blue-dot", false).unwrap();
        assert_eq!(*writes.lock().unwrap(), [(0xE3, 7)], "{name}");
    }
    // The live list always comes first.
    let (mut m, _) = monitor("AUS", "PG32UCDM", Some("(vcp(10 EF))"));
    assert_eq!(m.capabilities().unwrap().raw, "(vcp(10 EF))");
    assert!(offered_private(&mut m).is_empty());
}

#[test]
fn other_makers_never_get_asus_codes() {
    // Worst case: 0xEF happens to read like ASUS's vendor ID and the monitor lists the same codes.
    for (maker, name) in [("DEL", "U2723QE"), ("VSC", "VX2758"), ("AOC", "G4309VX_D"), ("XYZ", "XG27ACDMS")] {
        let (mut m, writes) = monitor(maker, name, Some("(vcp(10 12 14(05 0B) DC(01 02 04) E3(00 07) E6 EB(00 01) EF F3(01 02) FD(0029) FF))"));
        assert_eq!((m.is_asus(), m.is_asus_vcp(), m.old_layout(), m.profile_match().trust), (false, false, false, ProfileTrust::GenericNonAsus), "{name}");
        assert!(m.features(true).iter().all(|f| !is_private(f.code) && f.group != "Spatial"), "{name}");
        for key in ["osd", "mode", "crosshair", "blue-light"] { assert!(m.feature(key).is_none(), "{name} {key}"); }
        let p: profiles::MonitorProfile = serde_json::from_str(r#"{"name":"p","model":"XG27ACDMS","vcp_values":{"0x10":40,"0xDC":5,"0xE3":7,"0xFD":1}}"#).unwrap();
        profiles::apply_profile(&mut m, &p).unwrap();
        assert_eq!(*writes.lock().unwrap(), [(0x10, 40)], "{name}");
        assert!(firmware::check_monitor(&mut m).unwrap_err().contains("isn't an ASUS monitor"), "{name}");
    }
}
