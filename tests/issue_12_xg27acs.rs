//! Regression tests for GitHub Issue #12 (ROG XG27ACS) and related fixes:
//! - Dynamic Crosshair (`0xE3` = 13..15) offered only where declared in capabilities,
//! - Gamma (`0x72`) reading and writing across low-byte caps, high-byte caps, and bare `72` caps,
//! - Color Temperature (`0x14`) read-only decoding of MCCS `0x01` (sRGB) and `0x02` (Native),
//! - Support report safe read-only scanning of unmapped advertised VCP codes (e.g. `0xDD`).

use std::{collections::HashMap, sync::{Arc, Mutex}};
use asusdisplay::{
    Ddc, Edid, Monitor, Vcp,
    device::monitor::choice_is_declared,
    platform::report::{generate_device_report, is_report_scan_skipped},
};

/// Exact capabilities string from Issue #12 (XG27ACS, firmware 102, panel 0x50, VCP table 2.7).
const XG27ACS_CAPS: &str = "(prot(monitor)type(LCD)model(XG27ACS)cmds(01 02 03 07 0C E3 F3)vcp(04 08 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 60(0F 11 1A) 62 72(50 64 78 8C A0) 87(00 0A 14 1E 28 32 3C 46 50 5A 64) 8A CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) DC(01 02 03 04 05 06 07 08) DD(00 01) E0 E1(00 01) E2(01 02 03) E3(00 07 08 09 0A 0B 0C) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6 E7(00 01) E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) EB( 00 01 02 03 04 05 06 07) EE EF F0(00 01) FA(01 02 03 04) FB(01 02 03 04 05 06 07 08 09 0A 0B) FC(001F) FD(0003) FF))mswhql(1)asset_eep(40)mccs_ver(2.2))";

/// High-byte gamma + declared Dynamic Crosshair (`0D 0E 0F`), matching PG32UCWM / XG27AQDMES.
const PG32UCWM_CAPS: &str = "(prot(monitor)type(LCD)model(PG32UCWM)cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 45 47 52 5F(0001) 60(0F 11 12 1A) 61(01 02 03) 62 72(5000 6400 7800 8C00 A000) 87 8A 8D(01 02) C0 C5(00 01) CC(01 02) D1(00 01 02 03) D6(01 05) DC(0000 0100 0200 01 02 04 05 06 07 08 09 0A) E1(00 01) E2(0000 0100 0200 01 02 03 04) E3(00 07 08 09 0A 0B 0C 0D 0E 0F) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6 E7(00 01) E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(01 FF) EE(00 01) EF F8(00 02 04 08) F9 FA(01 02 03 04) FB(01 02) FC(089F) FD(6979) FF)mswhql(1)mccs_ver(2.2)asset_eep(40))";

/// Bare `72` + declared Dynamic Crosshair + `DD(00 01)`, matching XG27ACDMS.
const XG27ACDMS_CAPS: &str = "(prot(monitor)type(LCD)model(XG27ACDMS)cmds(01 02 03 07 0C E3 F3)vcp(04 08 0B 0C 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 5F(0005) 60(11 0F 1A) 61(01 02) 72 87 8A C0 CC(01 02) D6(01 05) DC(0000 0100 0200 01 02 04 05 06 07 08 09 0A) DD(00 01) E1(00 01) E2(0000 0100 00 01 02 03 04) E3(00 07 08 09 0a 0b 0c 0d 0e 0f) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6 E7(00 01) E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(00 01) EE EF F8(00 02 04 08) F9 FA FB FC(0C1F) FD(7879) FF)mswhql(1)asset_eep(40)mccs_ver(2.5))";

#[derive(Default)]
struct BusState {
    values: HashMap<u8, Vcp>,
    gets: Vec<u8>,
    sets: Vec<(u8, u16)>,
}

type SharedBus = Arc<Mutex<BusState>>;

struct FakeDdc {
    bus: SharedBus,
    caps: String,
}

impl Ddc for FakeDdc {
    fn get(&mut self, code: u8) -> asusdisplay::Result<Vcp> {
        let mut st = self.bus.lock().unwrap();
        st.gets.push(code);
        st.values.get(&code).copied().ok_or_else(|| format!("0x{code:02X} unsupported"))
    }
    fn set(&mut self, code: u8, value: u16) -> asusdisplay::Result<()> {
        let mut st = self.bus.lock().unwrap();
        st.sets.push((code, value));
        st.values.get_mut(&code).map(|v| v.current = value).ok_or_else(|| format!("0x{code:02X} unsupported"))
    }
    fn capabilities(&mut self) -> asusdisplay::Result<String> { Ok(self.caps.clone()) }
}

fn make_monitor(model: &str, caps: &str, entries: &[(u8, u16, u16)]) -> (Monitor, SharedBus) {
    let bus = Arc::new(Mutex::new(BusState {
        values: entries.iter().map(|&(c, current, max)| (c, Vcp { current, max })).collect(),
        gets: Vec::new(),
        sets: Vec::new(),
    }));
    let edid = Edid { manufacturer: "AUS".into(), name: Some(model.into()), serial: None };
    let mut m = Monitor::new(Box::new(FakeDdc { bus: bus.clone(), caps: caps.into() }), "fake".into(), None, Some(edid), None);
    m.set_skip_sleeps(true);
    (m, bus)
}

fn xg27acs_fixture() -> (Monitor, SharedBus) {
    make_monitor("XG27ACS", XG27ACS_CAPS, &[
        (0x10, 55, 100), (0x12, 80, 100), (0x14, 0x0002, 11), (0x16, 100, 100), (0x18, 96, 100), (0x1A, 91, 100),
        (0x60, 0x000F, 26), (0x62, 50, 100), (0x72, 0x0078, 160), (0x87, 50, 100), (0x8A, 50, 100), (0xCC, 2, 39),
        (0xD6, 1, 5), (0xDC, 0x000A, 10), (0xDD, 0, 1), (0xE0, 9, 20), (0xE1, 0, 1), (0xE2, 0, 254), (0xE3, 0, 12),
        (0xE4, 0, 5), (0xE5, 254, 254), (0xE6, 254, 254), (0xE7, 0, 1), (0xE9, 0x141E, 0x6478), (0xEA, 0, 2),
        (0xEE, 254, 254), (0xEF, 0x00B1, 0x0207), (0xF0, 0, 0), (0xFA, 1, 3), (0xFB, 0x0107, 0xFFFF),
        (0xFC, 0x0011, 0x849F), (0xFD, 0x0041, 0x00FD), (0xFF, 0x0050, 102),
    ])
}

fn offered(m: &mut Monitor, key: &str) -> Vec<String> {
    let f = m.feature(key).unwrap();
    let declared = m.capabilities().unwrap().values(f.code).unwrap().to_vec();
    f.choices.iter().filter(|c| choice_is_declared(&f, c.raw, &declared)).map(|c| c.name.to_string()).collect()
}

// ============================================================================
// 1. Dynamic Crosshair (0xE3 = 13..15)
// ============================================================================

#[test]
fn dynamic_crosshairs_are_only_offered_when_declared_in_capabilities() {
    // XG27ACS stops at 0x0C (max 12): dynamic crosshairs must NOT be forced onto it.
    let (mut acs, _) = xg27acs_fixture();
    let acs_offered = offered(&mut acs, "crosshair");
    assert_eq!(acs_offered, ["off", "blue-dot", "green-dot-2", "blue-mini-duplex", "green-mini-duplex", "blue-heavy-duplex", "green-heavy-duplex"]);
    let f = acs.feature("crosshair").unwrap();
    for dyn_name in ["dynamic-dot", "dynamic-mini-duplex", "dynamic-heavy-duplex"] {
        assert!(acs.write(&f, dyn_name, false).is_err(), "XG27ACS must reject undeclared {dyn_name}");
    }
    // PG32UCWM and XG27ACDMS explicitly declare 0x0D..0x0F and must offer + write + decode them.
    for (model, caps) in [("PG32UCWM", PG32UCWM_CAPS), ("XG27ACDMS", XG27ACDMS_CAPS)] {
        let (mut mon, bus) = make_monitor(model, caps, &[(0xE3, 0, 15), (0xEF, 0x00B1, 0x0217), (0xFF, 0x30, 102)]);
        assert_eq!(
            offered(&mut mon, "crosshair"),
            ["off", "blue-dot", "green-dot-2", "blue-mini-duplex", "green-mini-duplex", "blue-heavy-duplex", "green-heavy-duplex",
             "dynamic-dot", "dynamic-mini-duplex", "dynamic-heavy-duplex"],
            "{model}"
        );
        let before = bus.lock().unwrap().values.clone();
        let f = mon.feature("crosshair").unwrap();
        for (name, raw, label) in [
            ("dynamic-dot", 13u16, "Dynamic Dot"),
            ("dynamic-mini-duplex", 14, "Dynamic Mini Duplex"),
            ("dynamic-heavy-duplex", 15, "Dynamic Heavy Duplex"),
        ] {
            mon.write(&f, name, false).unwrap();
            assert_eq!(bus.lock().unwrap().values[&0xE3].current, raw, "{model} {name}");
            let r = mon.read(&f).unwrap();
            assert_eq!((r.text.as_str(), r.selected.as_deref()), (label, Some(name)), "{model} {name}");
        }
        mon.write(&f, "off", false).unwrap();
        assert_eq!(bus.lock().unwrap().values, before, "{model}: unrelated VCP changed");
    }
}

// ============================================================================
// 2. Gamma (0x72): low-byte caps, high-byte caps, and bare `72` caps
// ============================================================================

#[test]
fn xg27acs_low_byte_gamma_reads_and_writes_low_byte() {
    let (mut m, bus) = xg27acs_fixture();
    assert_eq!(offered(&mut m, "gamma"), ["1.8", "2.0", "2.2", "2.4", "2.6"]);
    let f = m.feature("gamma").unwrap();
    let r = m.read(&f).unwrap();
    assert!(!r.unavailable && r.text == "2.2" && r.selected.as_deref() == Some("2.2"), "got {r:?}");

    for (name, expected_raw) in [("1.8", 0x0050u16), ("2.0", 0x0064), ("2.2", 0x0078), ("2.4", 0x008C), ("2.6", 0x00A0)] {
        m.write(&f, name, false).unwrap();
        assert_eq!(bus.lock().unwrap().values[&0x72].current, expected_raw, "low-byte write for {name}");
        let got = m.read(&f).unwrap();
        assert_eq!((got.text.as_str(), got.selected.as_deref()), (name, Some(name)));
    }
    // Numeric inputs normalize to low byte; malformed 0x7805 and undeclared 2.5 are rejected without --force.
    m.write(&f, "0x7800", false).unwrap();
    assert_eq!(bus.lock().unwrap().values[&0x72].current, 0x0078);
    assert!(m.write(&f, "0x7805", false).is_err());
    assert_eq!(f.choice_for(0x7805), None);
    assert!(m.write(&f, "2.5", false).is_err());
    m.write(&f, "2.5", true).unwrap();
    assert_eq!(bus.lock().unwrap().values[&0x72].current, 0x0096);
    // Raw numeric with --force preserves exact value.
    m.write(&f, "0x7800", true).unwrap();
    assert_eq!(bus.lock().unwrap().values[&0x72].current, 0x7800);
}

#[test]
fn pg32ucwm_high_byte_gamma_reads_and_writes_high_byte() {
    let (mut m, bus) = make_monitor("PG32UCWM", PG32UCWM_CAPS, &[(0x72, 0x7800, 0xA000), (0xEF, 0x00B1, 0x0217), (0xFF, 0x30, 102)]);
    assert_eq!(offered(&mut m, "gamma"), ["1.8", "2.0", "2.2", "2.4", "2.6"]);
    let f = m.feature("gamma").unwrap();
    assert_eq!(m.read(&f).unwrap().text, "2.2");

    for (name, expected_raw) in [("1.8", 0x5000u16), ("2.0", 0x6400), ("2.2", 0x7800), ("2.4", 0x8C00), ("2.6", 0xA000)] {
        m.write(&f, name, false).unwrap();
        assert_eq!(bus.lock().unwrap().values[&0x72].current, expected_raw, "high-byte write for {name}");
        assert_eq!(m.read(&f).unwrap().text, name);
    }
    m.write(&f, "0x78", false).unwrap();
    assert_eq!(bus.lock().unwrap().values[&0x72].current, 0x7800);
    assert!(m.write(&f, "0x7805", false).is_err());
    assert!(m.write(&f, "2.5", false).is_err());
    m.write(&f, "2.5", true).unwrap();
    assert_eq!(bus.lock().unwrap().values[&0x72].current, 0x9600);
}

#[test]
fn pg49wcd_and_pg34wcdm_low_byte_gamma_variants() {
    // PG49WCD declares 72(50 78 96) => 1.8, 2.2, 2.5.
    let pg49_caps = "(prot(monitor)type(LCD)model(PG49WCD)vcp(72(50 78 96) EF FF))";
    let (mut pg49, bus) = make_monitor("PG49WCD", pg49_caps, &[(0x72, 0x0096, 0x0096), (0xEF, 0x00B1, 0x0207), (0xFF, 1, 100)]);
    assert_eq!(offered(&mut pg49, "gamma"), ["1.8", "2.2", "2.5"]);
    let f = pg49.feature("gamma").unwrap();
    assert_eq!(pg49.read(&f).unwrap().text, "2.5");
    pg49.write(&f, "2.5", false).unwrap();
    assert_eq!(bus.lock().unwrap().values[&0x72].current, 0x0096);
    assert!(pg49.write(&f, "2.4", false).is_err());

    // PG34WCDM declares 72(50 60 78 90 A0): 1.8/2.2/2.6 map cleanly and unverified 0x60/0x90 are not misdecoded.
    let pg34_caps = "(prot(monitor)type(LCD)model(PG34WCDM)vcp(72(50 60 78 90 A0) EF FF))";
    let (mut pg34, bus34) = make_monitor("PG34WCDM", pg34_caps, &[(0x72, 0x0060, 0x00A0), (0xEF, 0x00B1, 0x0207), (0xFF, 1, 100)]);
    assert_eq!(offered(&mut pg34, "gamma"), ["1.8", "2.2", "2.6"]);
    let f34 = pg34.feature("gamma").unwrap();
    assert_eq!(pg34.read(&f34).unwrap().text, "unknown (0x0060)");
    pg34.write(&f34, "2.2", false).unwrap();
    assert_eq!(bus34.lock().unwrap().values[&0x72].current, 0x0078);
    assert_eq!(pg34.read(&f34).unwrap().text, "2.2");
}

#[test]
fn bare_72_gamma_keeps_high_byte_default_and_detects_low_byte_live_reading() {
    // XG27ACDMS: bare `72`, live 0x7800 / max 0x0096 => writes high-byte (0x8C00, 0x9600).
    let (mut dms, bus_dms) = make_monitor("XG27ACDMS", XG27ACDMS_CAPS, &[(0x72, 0x7800, 0x0096), (0xEF, 0x00B1, 0x0217), (0xFF, 0x30, 102)]);
    let f = dms.feature("gamma").unwrap();
    assert_eq!(dms.read(&f).unwrap().text, "2.2");
    dms.write(&f, "2.4", false).unwrap();
    assert_eq!(bus_dms.lock().unwrap().values[&0x72].current, 0x8C00);
    dms.write(&f, "2.5", false).unwrap();
    assert_eq!(bus_dms.lock().unwrap().values[&0x72].current, 0x9600);

    // ProArt: bare `72`, live 0x7800 / max 0xA000 => high-byte.
    let (mut pa, bus_pa) = make_monitor("PA32UCXR", "(vcp(72 EF FF))", &[(0x72, 0x7800, 0xA000), (0xEF, 0x00B1, 0x0217), (0xFF, 1, 100)]);
    let f_pa = pa.feature("gamma").unwrap();
    pa.write(&f_pa, "2.0", false).unwrap();
    assert_eq!(bus_pa.lock().unwrap().values[&0x72].current, 0x6400);

    // Bare `72` whose live monitor returns low-byte (0x0078 / 0x00A0) => detects low byte and writes 0x008C.
    let (mut low, bus_low) = make_monitor("XG27TEST", "(vcp(72 EF FF))", &[(0x72, 0x0078, 0x00A0), (0xEF, 0x00B1, 0x0207), (0xFF, 1, 100)]);
    let f_low = low.feature("gamma").unwrap();
    assert_eq!(low.read(&f_low).unwrap().text, "2.2");
    low.write(&f_low, "2.4", false).unwrap();
    assert_eq!(bus_low.lock().unwrap().values[&0x72].current, 0x008C);

    // Bare `72` when locked (0x00FE / 0x00FE) => uses verified profile gamma if known (XG27ACS -> low byte), else defaults to high byte (PG32UCDM).
    let (mut locked, bus_locked) = make_monitor("PG32UCDM", "(vcp(72 EF FF))", &[(0x72, 0x00FE, 0x00FE), (0xEF, 0x00B1, 0x0207), (0xFF, 1, 100)]);
    let f_locked = locked.feature("gamma").unwrap();
    assert!(locked.read(&f_locked).unwrap().unavailable);
    locked.write(&f_locked, "2.2", false).unwrap();
    assert_eq!(bus_locked.lock().unwrap().values[&0x72].current, 0x7800);

    let (mut locked_acs, bus_locked_acs) = make_monitor("XG27ACS", "(vcp(72 EF FF))", &[(0x72, 0x00FE, 0x00FE), (0xEF, 0x00B1, 0x0207), (0xFF, 1, 102)]);
    let f_locked_acs = locked_acs.feature("gamma").unwrap();
    assert!(locked_acs.read(&f_locked_acs).unwrap().unavailable);
    locked_acs.write(&f_locked_acs, "2.2", false).unwrap();
    assert_eq!(bus_locked_acs.lock().unwrap().values[&0x72].current, 0x0078);
}

// ============================================================================
// 3. Color Temperature (0x14) decoding of 0x0001 (sRGB) and 0x0002 (Native)
// ============================================================================

#[test]
fn color_temp_decodes_mccs_srgb_and_native_without_offering_them_as_writable() {
    let (mut acs, _) = xg27acs_fixture();
    let f = acs.feature("color-temp").unwrap();
    // 0x0002 (from Drehmini's report in sRGB Cal mode) decodes as Native, read-only (selected = None).
    let r = acs.read(&f).unwrap();
    assert!(!r.unavailable && r.text == "Native" && r.selected.is_none(), "got {r:?}");
    // RGB gains stay locked because Color Temp != User (0x0B).
    let red = acs.feature("red").unwrap();
    assert!(acs.read(&red).unwrap().unavailable);

    // Neither sRGB nor Native is in f.choices or declared choices, and writing them without --force fails.
    assert!(!f.choices.iter().any(|c| matches!(c.raw, 0x01 | 0x02)));
    assert_eq!(offered(&mut acs, "color-temp"), ["4000k", "5000k", "6500k", "7500k", "8200k", "9300k", "10000k", "user"]);
    for bad in ["srgb", "native", "1", "2"] {
        assert!(acs.write(&f, bad, false).is_err(), "undeclared color-temp {bad} must be rejected");
    }

    // Also test 0x0001 (sRGB) and high-byte masked 0x0101 / 0x0102 across Gaming, MainStream, and ProArt.
    for (model, caps) in [
        ("XG27ACS", "(vcp(14(03 04 05 06 07 08 09 0B) EF))"),
        ("VG27AQL1A", "(vcp(14(05 06 08 0B) EF))"),
        ("PA32QCV", "(vcp(14(04 05 08 0E 0F 11) EF))"),
    ] {
        for (raw, expected) in [(0x0001u16, "sRGB"), (0x0101, "sRGB"), (0x0002, "Native"), (0x0102, "Native")] {
            let (mut m, _) = make_monitor(model, caps, &[(0x14, raw, 11), (0xEF, 0x00B1, 0x0207)]);
            let cf = m.feature("color-temp").unwrap();
            let got = m.read(&cf).unwrap();
            assert!(!got.unavailable && got.text == expected && got.selected.is_none(), "{model} 0x{raw:04X}: {got:?}");
        }
    }
}

// ============================================================================
// 4. Support Report: XG27ACS decoding + safe unmapped advertised VCP scan
// ============================================================================

#[test]
fn xg27acs_support_report_decodes_gamma_and_colortemp_and_scans_0xdd_safely() {
    let (mut m, bus) = xg27acs_fixture();
    let report = generate_device_report(&mut m);

    assert!(report.contains(XG27ACS_CAPS), "raw capabilities must stay verbatim");
    assert!(report.contains("| `0x14` | Color Temperature | `color-temp` | Native | 11 | `0x0002`"), "{report}");
    assert!(report.contains("| `0x72` | Gamma | `gamma` | 2.2 | 160 | `0x0078`"), "{report}");
    assert!(!report.contains("unknown (0x0002)") && !report.contains("unknown (0x0078)"), "{report}");
    assert!(report.contains("## Unmapped Advertised VCP Scan"), "{report}");
    assert!(report.contains("| `0xDD` | 0 (`0x0000`) | 1 (`0x0001`) | `0x00` / `0x00` |"), "{report}");

    let gets = &bus.lock().unwrap().gets;
    assert!(gets.contains(&0xDD), "advertised 0xDD must be read");
    for forbidden in [0x04u8, 0x08, 0xE8, 0xEB, 0xEC] {
        assert!(!gets.contains(&forbidden), "support report must never read write-only code 0x{forbidden:02X}");
    }
}

#[test]
fn support_report_scans_unmapped_advertised_codes_and_skips_dangerous_and_unadvertised_codes() {
    let (mut m, bus) = make_monitor("PG32UCWM", PG32UCWM_CAPS, &[
        (0x02, 1, 2), (0x04, 0, 1), (0x05, 0, 1), (0x08, 0, 1), (0x10, 70, 100), (0x12, 80, 100),
        (0x14, 5, 11), (0x16, 100, 100), (0x18, 100, 100), (0x1A, 100, 100), (0x45, 2, 3), (0x47, 3, 5),
        (0x52, 0x10, 0xFF), (0x5F, 1, 5), (0x60, 0x0F, 0x1A), (0x61, 2, 3), (0x62, 50, 100),
        (0x72, 0x7800, 0xA000), (0x87, 50, 100), (0x8A, 50, 100), (0x8D, 2, 2), (0xC0, 42, 0),
        (0xC5, 1, 1), (0xCC, 2, 39), (0xD1, 2, 3), (0xD6, 1, 5), (0xDC, 4, 0x020A), (0xDD, 0x99, 0x99),
        (0xE1, 0, 1), (0xE2, 0, 0x0207), (0xE3, 13, 15), (0xE4, 0, 5), (0xE5, 0, 4), (0xE6, 0, 4),
        (0xE7, 0, 1), (0xE8, 0, 8), (0xE9, 0x141E, 0x6478), (0xEA, 0, 2), (0xEB, 0, 7), (0xEC, 0, 1),
        (0xEE, 0, 1), (0xEF, 0x00B1, 0x0217), (0xF8, 4, 8), (0xF9, 1, 3), (0xFA, 1, 4),
        (0xFB, 0x0102, 0xFFFF), (0xFC, 0x0811, 0x089F), (0xFD, 0x6829, 0x6979), (0xFF, 0x30, 102),
    ]);
    let report = generate_device_report(&mut m);
    let unmapped_section = report.split("## Unmapped Advertised VCP Scan").nth(1).expect("unmapped section missing");

    // Unmapped advertised safe codes appear in the new section.
    for code in ["0x45", "0x47", "0x5F", "0x61", "0xC5", "0xD1"] {
        assert!(unmapped_section.contains(&format!("| `{code}` |")), "missing {code} in:\n{unmapped_section}");
    }
    // Covered features and 0xE0..0xFF must NOT be duplicated in Unmapped Advertised VCP Scan.
    for dup in ["0x10", "0x72", "0xDC", "0xE3", "0xFD", "0xFF"] {
        assert!(!unmapped_section.contains(&format!("| `{dup}` |")), "duplicate {dup} in:\n{unmapped_section}");
    }
    // Unadvertised 0xDD must NOT be probed (avoids phantom replies on models like PG39WCDM).
    let gets = &bus.lock().unwrap().gets;
    assert!(!gets.contains(&0xDD), "unadvertised 0xDD must never be probed");
    // Write-only / reset / action / FIFO codes must NEVER be probed.
    for skipped in [0x02u8, 0x04, 0x05, 0x08, 0x52, 0xE8, 0xEB, 0xEC] {
        assert!(!gets.contains(&skipped), "must never probe 0x{skipped:02X}");
    }
    // Verify skip predicate covers every MCCS write-only/reset/table/command code.
    for code in [0x00u8, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x08, 0x0A, 0x0B, 0x0C, 0x1E, 0x1F, 0x52, 0x74, 0x75, 0x76, 0xB0, 0xC2, 0xC4, 0xC7, 0xCF, 0xD6, 0xE2, 0xE8, 0xEB, 0xEC] {
        assert!(is_report_scan_skipped(code), "0x{code:02X} must be skipped");
    }
    for safe in [0x45u8, 0x47, 0x5F, 0x61, 0xC5, 0xD1, 0xDD] {
        assert!(!is_report_scan_skipped(safe), "0x{safe:02X} must be allowed");
    }
}

#[test]
fn support_report_omits_unmapped_section_when_all_advertised_codes_are_covered() {
    let caps = "(prot(monitor)type(LCD)model(PG39WCDM)vcp(02 04 08 10 12 14(05 0B) 72(50 64 78 8C A0) DC(05) EF FF))";
    let (mut m, bus) = make_monitor("PG39WCDM", caps, &[
        (0x10, 40, 100), (0x12, 80, 100), (0x14, 5, 11), (0x72, 0x0078, 160), (0xDC, 5, 10), (0xEF, 0x00B1, 0x0207), (0xFF, 0x50, 103),
    ]);
    let report = generate_device_report(&mut m);
    assert!(!report.contains("## Unmapped Advertised VCP Scan"), "{report}");
    assert!(!bus.lock().unwrap().gets.contains(&0xDD));
}

#[test]
fn support_report_keeps_old_layout_0xec_crosshair_readable() {
    let caps = "(prot(monitor)type(LCD)model(XG27UQ)vcp(10 DC(03 0B 0D 0E 11 12 13 14) EC(00 01 02 03 04 05 06) EF(00 01 02 03) FF))";
    let (mut m, _) = make_monitor("XG27UQ", caps, &[
        (0x10, 50, 100), (0xDC, 0x11, 0x14), (0xEC, 6, 11), (0xEF, 1, 3), (0xFF, 1, 100),
    ]);
    let report = generate_device_report(&mut m);
    assert!(report.contains("old DisplayWidget") && report.contains("| `0xEC` | Crosshair | `crosshair` | Green Target Point |"), "{report}");
    assert!(report.contains("| `0xEC` | 6 (`0x0006`)"), "{report}");
}
