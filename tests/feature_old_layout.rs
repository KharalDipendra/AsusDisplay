//! ROG XG27UQ (issue #11): made for the older "ASUS DisplayWidget" app, so its private codes mean different things.
//! Capabilities and values are the reporter's.

use std::{collections::{BTreeSet, HashMap}, sync::{Arc, Mutex}};
use asusdisplay::{Ddc, Edid, Monitor, Vcp, profiles::{apply_profile, capture_profile}};

const XG27UQ_CAPS: &str = "(prot(monitor)type(LCD)model(XG27)cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 14(05 06 08 0B) 16 18 1A 52 60(0F 10 11 12) 62 72(50 78 96) 86(02 0B) 8A 8D(01 02) 95 96 97 98 AC AE B6 C6 C8 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 30 31) D6(01 04 05) DC(03 0B 0D 0E 11 12 13 14) DF E2(00 01 02 03 04 05) E4(00 01) E6(00 01) E9(00 01) EA(00 01) EB(00 01) EC(00 01 02 03 04 05 06) EE(00 1E 28 32 3C 5A) EF(00 01 02 03) F0(00 01 02 03 04) F2(01 02) F3(00 01) F4(00 01) F6(00 01 02))mswhql(1)asset_eep(40)mccs_ver(2.2))";
const XG27UQ_VALUES: &[(u8, u16, u16)] = &[
    (0x10, 90, 100), (0x12, 80, 100), (0x14, 5, 12), (0x16, 100, 100), (0x18, 100, 100), (0x1A, 100, 100), (0x60, 0x0F, 18), (0x62, 50, 100), (0x72, 0x78, 150), (0x8A, 50, 100), (0x8D, 2, 2),
    (0x95, 1920, 3824), (0x96, 1080, 2141), (0x97, 100, 100), (0x98, 100, 100), (0xCC, 4, 49), (0xD6, 1, 5), (0xDC, 0x0D, 0x20),
    (0xE2, 0, 5), (0xE4, 0, 1), (0xE6, 0, 1), (0xE9, 0, 1), (0xEA, 0, 1), (0xEB, 0, 1), (0xEC, 0, 6), (0xEE, 0, 90), (0xEF, 0, 3), (0xF0, 0, 4), (0xF2, 0, 2), (0xF3, 0, 1), (0xF4, 1, 1), (0xF6, 0, 2), (0xFD, 0x62, 0xFF), (0xFF, 2, 2),
];
/// Every setting whose code means something else on, or is missing from, the current layout.
const OLD: [(&str, u8); 18] = [
    ("mode", 0xDC), ("gamma", 0x72), ("blue-light", 0xF0), ("shadow-boost", 0xEF), ("ascr", 0xE4), ("od", 0xE2), ("crosshair", 0xEC), ("crosshair-x", 0x95), ("crosshair-y", 0x96),
    ("timer", 0xEE), ("fps-counter", 0xF6), ("timer-x", 0x97), ("timer-y", 0x98),
    ("dynamic-dimming", 0xF3), ("power-indicator", 0xEA), ("power-key-lock", 0xEB), ("key-lock", 0xE9), ("usb-hub", 0xF4),
];

#[derive(Default)]
struct Bus { values: HashMap<u8, Vcp>, sets: Vec<(u8, u16)>, firmware: bool }
impl Bus {
    fn cur(&mut self, c: u8) -> &mut u16 { &mut self.values.get_mut(&c).unwrap().current }
    /// What changing one setting does to the others, from the XG27UQ manual, DisplayWidget and the reporter's readings.
    fn side_effects(&mut self, code: u8, value: u16) {
        match code {
            0xEC | 0xEE | 0xF6 if value != 0 => {
                for c in [0xEC, 0xEE, 0xF6] { if c != code { *self.cur(c) = 0; } }
                if code == 0xEC { self.values.insert(0x95, Vcp { current: 1920, max: if value <= 2 { 3722 } else { 3824 } }); }
            }
            0xF0 if value != 0 => for (c, v) in [(0xDC, 0x11), (0x10, 80), (0x12, 50), (0x14, 6), (0xEF, 0)] { *self.cur(c) = v; },
            0xF3 if value != 0 => *self.cur(0xE4) = 0,
            _ => {}
        }
    }
    /// Settings the monitor ignores right now.
    fn ignores(&mut self, code: u8) -> bool {
        match code { 0x95 | 0x96 => *self.cur(0xEC) == 0, 0x97 | 0x98 => *self.cur(0xEE) == 0 && *self.cur(0xF6) == 0, 0xE4 => *self.cur(0xF3) != 0, _ => false }
    }
}
struct FakeDdc { bus: Arc<Mutex<Bus>>, caps: Option<String> }
impl Ddc for FakeDdc {
    fn get(&mut self, code: u8) -> asusdisplay::Result<Vcp> { self.bus.lock().unwrap().values.get(&code).copied().ok_or_else(|| format!("0x{code:02X} unreadable")) }
    fn set(&mut self, code: u8, value: u16) -> asusdisplay::Result<()> {
        let mut b = self.bus.lock().unwrap();
        b.sets.push((code, value));
        if b.firmware { if b.ignores(code) { return Ok(()); } b.side_effects(code, value); }
        b.values.entry(code).or_insert(Vcp { current: 0, max: 0 }).current = value;
        Ok(())
    }
    fn capabilities(&mut self) -> asusdisplay::Result<String> { self.caps.clone().ok_or_else(|| "no capabilities".into()) }
}

fn monitor(name: &str, caps: Option<&str>, values: &[(u8, u16, u16)]) -> (Monitor, Arc<Mutex<Bus>>) { monitor_by("AUS", name, caps, values) }
fn monitor_by(maker: &str, name: &str, caps: Option<&str>, values: &[(u8, u16, u16)]) -> (Monitor, Arc<Mutex<Bus>>) {
    let bus = Arc::new(Mutex::new(Bus { values: values.iter().map(|&(c, current, max)| (c, Vcp { current, max })).collect(), ..Bus::default() }));
    let edid = Edid { manufacturer: maker.into(), name: Some(name.into()), serial: None };
    let mut m = Monitor::new(Box::new(FakeDdc { bus: bus.clone(), caps: caps.map(Into::into) }), "fake".into(), None, Some(edid), None);
    m.set_skip_sleeps(true);
    (m, bus)
}
fn xg27uq() -> (Monitor, Arc<Mutex<Bus>>) { monitor("ROG XG27UQ", Some(XG27UQ_CAPS), XG27UQ_VALUES) }
fn text(m: &mut Monitor, key: &str) -> String { let f = m.feature(key).unwrap(); m.read(&f).unwrap().text }
fn set(m: &mut Monitor, key: &str, v: &str) { let f = m.feature(key).unwrap(); m.write(&f, v, false).unwrap(); }

#[test]
fn shows_what_the_reporter_was_missing() {
    let (mut m, _) = xg27uq();
    let shown: Vec<_> = m.features(false).iter().map(|f| (f.key, f.code)).collect();
    for want in OLD { assert!(shown.contains(&want), "{want:?} not in {shown:?}"); }
    for (k, v) in [("mode", "sRGB"), ("gamma", "2.2"), ("crosshair", "Off"), ("timer", "Off"), ("fps-counter", "Off"), ("shadow-boost", "Off"), ("crosshair-x", "turn on a crosshair first"), ("blue-light", "0 / 4"), ("key-lock", "Off"), ("power-key-lock", "Off"), ("power-indicator", "Off"), ("dynamic-dimming", "Off"), ("usb-hub", "On")] { assert_eq!(text(&mut m, k), v, "{k}"); }
}

#[test]
fn writes_go_to_the_old_codes() {
    let cases = [
        ("mode", "user", 0xDC, 0x0E), ("mode", "rts", 0xDC, 0x12), ("mode", "fps", 0xDC, 0x13), ("mode", "cinema", 0xDC, 0x03), ("mode", "scenery", 0xDC, 0x0B), ("mode", "racing", 0xDC, 0x11), ("mode", "srgb", 0xDC, 0x0D), ("mode", "moba", 0xDC, 0x14),
        ("crosshair", "green-target", 0xEC, 6), ("crosshair", "off", 0xEC, 0), ("timer", "90", 0xEE, 90), ("timer", "off", 0xEE, 0), ("fps-counter", "graph", 0xF6, 2), ("crosshair-x", "+10", 0x95, 1930), ("crosshair-y", "0", 0x96, 0),
        ("timer-x", "0", 0x97, 0), ("timer-y", "-2", 0x98, 98), ("gamma", "2.5", 0x72, 0x96), ("blue-light", "4", 0xF0, 4), ("shadow-boost", "level2", 0xEF, 2), ("ascr", "on", 0xE4, 1), ("od", "3", 0xE2, 3),
        ("dynamic-dimming", "on", 0xF3, 1), ("power-indicator", "on", 0xEA, 1), ("power-key-lock", "on", 0xEB, 1), ("key-lock", "on", 0xE9, 1), ("usb-hub", "off", 0xF4, 0),
    ];
    for (key, input, code, value) in cases {
        let (mut m, bus) = xg27uq();
        set(&mut m, key, input);
        assert_eq!(bus.lock().unwrap().sets, [(code, value)], "{key} {input}");
    }
    // Values the monitor doesn't list are refused.
    let (mut m, bus) = xg27uq();
    for (key, input) in [("crosshair", "cyan-cross-1"), ("mode", "night-vision"), ("shadow-boost", "dynamic"), ("crosshair-x", "9999")] { let f = m.feature(key).unwrap(); assert!(m.write(&f, input, false).is_err(), "{key} {input}"); }
    assert!(bus.lock().unwrap().sets.is_empty());
}

#[test]
fn no_setting_from_the_current_layout_is_reachable() {
    // 0xEB is the power key lock here, 0xEA the power indicator, 0xF3 dynamic dimming, 0xF4 USB in standby: "osd", "fps-counter", "kvm" and "pip-mode" must not write them.
    let (mut m, _) = xg27uq();
    let private: BTreeSet<_> = m.features(true).iter().filter(|f| asusdisplay::protocol::catalog::is_private(f.code)).map(|f| (f.key, f.code)).collect();
    assert_eq!(private, OLD.into_iter().filter(|&(_, c)| asusdisplay::protocol::catalog::is_private(c)).collect());
    for k in ["osd", "reset", "kvm", "pip-mode", "osd-timeout", "pixel-cleaning", "hdr", "gameplus-position"] { assert!(m.feature(k).is_none(), "{k}"); }
}

#[test]
fn shadow_boost_is_reread_after_a_change() {
    // 0xEF doubles as the vendor check, whose reading is cached for the monitor's lifetime.
    let (mut m, _) = xg27uq();
    assert_eq!(text(&mut m, "shadow-boost"), "Off");
    set(&mut m, "shadow-boost", "level3");
    assert_eq!(text(&mut m, "shadow-boost"), "Level 3");
    assert!(m.old_layout());
}

#[test]
fn profiles_and_undo_cover_the_old_codes_only() {
    let (mut m, bus) = xg27uq();
    set(&mut m, "crosshair", "red-dial");
    let undo = m.capture_undo_snapshot();
    let mut profile = capture_profile(&mut m, "Mine").unwrap();
    assert_eq!((undo.get(&0xEC), profile.vcp_values.get("0xEC")), (Some(&1), Some(&1)));
    // A profile must never lock the buttons or cut USB power, nor write codes with no meaning here.
    for c in ["0xE9", "0xEA", "0xEB", "0xF4", "0xFD", "0xE6", "0xD6"] { assert!(!profile.vcp_values.contains_key(c), "{c}"); profile.vcp_values.insert(c.into(), 1); }
    for c in [0xE9, 0xEA, 0xEB, 0xF4] { assert!(!undo.contains_key(&c), "{c:02X}"); }
    set(&mut m, "crosshair", "off");
    bus.lock().unwrap().sets.clear();
    apply_profile(&mut m, &profile).unwrap();
    // The timer, FPS counter and positions are only re-read: nothing moved.
    assert_eq!(bus.lock().unwrap().sets, [(0xEC, 1)]);
}

/// Undo, compare and profiles must end on the saved settings although writing one changes others.
#[test]
fn restoring_survives_what_the_monitor_changes_by_itself() {
    let dial: &[(&str, &str)] = &[("mode", "racing"), ("blue-light", "2"), ("contrast", "70"), ("color-temp", "user"), ("shadow-boost", "level1"), ("crosshair", "red-dial"), ("crosshair-x", "3700")];
    let target: &[(&str, &str)] = &[("mode", "user"), ("blue-light", "0"), ("contrast", "30"), ("dynamic-dimming", "off"), ("ascr", "on"), ("crosshair", "green-target"), ("crosshair-x", "3800")];
    let timer: &[(&str, &str)] = &[("mode", "fps"), ("blue-light", "0"), ("contrast", "40"), ("dynamic-dimming", "on"), ("timer", "30"), ("timer-x", "20")];
    let fps: &[(&str, &str)] = &[("mode", "srgb"), ("blue-light", "0"), ("fps-counter", "graph"), ("timer-y", "40")];
    let no_filter: &[(&str, &str)] = &[("mode", "racing"), ("blue-light", "0"), ("contrast", "70")];
    let states = [dial, target, timer, fps, no_filter];
    for (from, to) in (0..states.len()).flat_map(|a| (0..states.len()).map(move |b| (a, b))) {
        let (mut m, bus) = xg27uq();
        bus.lock().unwrap().firmware = true;
        for (k, v) in states[to] { set(&mut m, k, v); }
        let (saved, profile) = (m.capture_undo_snapshot(), capture_profile(&mut m, "Mine").unwrap());
        for use_profile in [false, true] {
            for (k, v) in states[from] { set(&mut m, k, v); }
            if use_profile { apply_profile(&mut m, &profile).unwrap(); } else { m.restore_compare_snapshot(&saved).unwrap(); }
            let mut b = bus.lock().unwrap();
            for (&c, &v) in &saved { if !b.ignores(c) { assert_eq!(*b.cur(c), v, "0x{c:02X}, state {from} -> {to}, profile: {use_profile}"); } }
        }
    }
}

#[test]
fn a_profile_from_the_other_kind_of_monitor_only_brings_standard_settings() {
    use asusdisplay::profiles::MonitorProfile;
    let profile = |model: &str, v: &[(&str, u16)], old_layout: Option<bool>| MonitorProfile { name: "P".into(), model: model.into(), vcp_values: v.iter().map(|&(c, n)| (c.to_string(), n)).collect(), asus_compat: Default::default(), old_layout };
    // Current monitor -> XG27UQ: its timer, FPS counter and KVM would become ASCR, the power light and Dynamic Dimming.
    let (mut m, bus) = xg27uq();
    apply_profile(&mut m, &profile("XG27ACDMS", &[("0x10", 40), ("0x72", 0x6400), ("0xDC", 5), ("0xE4", 1), ("0xEA", 1), ("0xEE", 1), ("0xF3", 1)], None)).unwrap();
    assert_eq!(bus.lock().unwrap().sets, [(0x10, 40)]);
    // XG27UQ -> current monitor (both with 0xEC and without 0xEC via 0xDC >= 0x0B or explicit old_layout).
    let (mut m, bus) = monitor("XG27ACDMS", Some("(vcp(10 DC(01 05) E4(00 01) EE(00 01) EF))"), &[(0x10, 50, 100), (0xDC, 1, 10), (0xE4, 0, 5), (0xEE, 0, 1), (0xEF, 0xB1, 0x0217)]);
    apply_profile(&mut m, &profile("ROG XG27UQ", &[("0x10", 40), ("0x95", 1920), ("0xDC", 0x11), ("0xE4", 1), ("0xEC", 1), ("0xEE", 30)], None)).unwrap();
    assert_eq!(bus.lock().unwrap().sets, [(0x10, 40)]);
    bus.lock().unwrap().sets.clear();
    apply_profile(&mut m, &profile("ROG XG27UQ", &[("0x10", 45), ("0xDC", 0x11), ("0xE4", 1)], None)).unwrap();
    assert_eq!(bus.lock().unwrap().sets, [(0x10, 45)]);
    bus.lock().unwrap().sets.clear();
    apply_profile(&mut m, &profile("XG27UQ", &[("0x10", 55), ("0xE4", 1)], Some(true))).unwrap();
    assert_eq!(bus.lock().unwrap().sets, [(0x10, 55)]);
}

#[test]
fn clearing_old_blue_light_happens_before_mode_restore() {
    let (mut m, bus) = xg27uq();
    bus.lock().unwrap().firmware = true;
    set(&mut m, "mode", "user");
    set(&mut m, "blue-light", "0");
    let saved = m.capture_undo_snapshot();
    set(&mut m, "blue-light", "2");
    bus.lock().unwrap().sets.clear();
    m.restore_compare_snapshot(&saved).unwrap();
    let sets = bus.lock().unwrap().sets.clone();
    let f0_pos = sets.iter().position(|&(c, v)| c == 0xF0 && v == 0).expect("0xF0=0 written");
    let dc_pos = sets.iter().position(|&(c, v)| c == 0xDC && v == 0x0E).expect("0xDC=0x0E written");
    assert!(f0_pos < dc_pos, "Blue Light must turn off before restoring GameVisual mode: {sets:?}");
}

#[test]
fn settings_that_cant_do_anything_right_now_say_so() {
    let (mut m, bus) = xg27uq();
    for (k, v) in [("crosshair-y", "turn on a crosshair first"), ("timer-x", "turn on the timer or FPS counter first"), ("key-lock", "Off")] { assert_eq!(text(&mut m, k), v); }
    set(&mut m, "fps-counter", "number");
    assert_eq!((text(&mut m, "timer-x"), text(&mut m, "key-lock")), ("100 / 100".into(), "turn off the crosshair, timer and FPS counter first".into()));
    // A lock that is already on can always be turned off here.
    bus.lock().unwrap().values.insert(0xE9, Vcp { current: 1, max: 1 });
    assert_eq!(text(&mut m, "key-lock"), "On");
    // A monitor that doesn't answer doesn't block anything.
    bus.lock().unwrap().values.remove(&0xEC);
    assert_eq!(text(&mut m, "crosshair-x"), "1920 / 3824");
}

#[test]
fn only_a_positive_match_selects_the_old_layout() {
    let values = |ef: Option<(u16, u16)>| { let mut v: Vec<_> = XG27UQ_VALUES.iter().copied().filter(|x| x.0 != 0xEF).collect(); v.extend(ef.map(|(c, m)| (0xEF, c, m))); v };
    let private = |m: &mut Monitor| m.features(false).iter().filter(|f| asusdisplay::protocol::catalog::is_private(f.code)).count();
    // Unreadable 0xEF or capabilities: as before, nothing private is offered.
    for (caps, ef) in [(Some(XG27UQ_CAPS), None), (None, Some((0, 3)))] {
        let (mut m, _) = monitor("ROG XG27UQ", caps, &values(ef));
        assert!(!m.old_layout() && private(&mut m) == 0, "{caps:?} {ef:?}");
    }
    // Another maker's monitor never matches, while ASUS's legacy ACI maker ID does.
    let (mut m, _) = monitor_by("XYZ", "ROG XG27UQ", Some(XG27UQ_CAPS), XG27UQ_VALUES);
    assert!(!m.old_layout() && private(&mut m) == 0);
    let (mut m, _) = monitor_by("ACI", "ROG XG27UQ", Some(XG27UQ_CAPS), XG27UQ_VALUES);
    assert!(m.old_layout() && private(&mut m) > 0);
    // An ASUS vendor ID means the current layout whatever the modes look like (PG49WCD lists the old ones); so does a normal mode list.
    let current = "(vcp(10 DC(01 02 04 05 06 07 08) E3(00 01) EC(00 01) EF))";
    for (name, caps, ef) in [("PG49WCD", XG27UQ_CAPS, (0xB1, 0x0217)), ("XG27AQ", current, (0xB1, 0x0110)), ("XG27AQ", current, (0, 3))] {
        let (mut m, _) = monitor(name, Some(caps), &values(Some(ef)));
        assert!(!m.old_layout() && m.feature("crosshair").unwrap().code == 0xE3 && m.feature("reset").unwrap().code == 0xEC, "{name}");
    }
}

#[test]
fn position_needs_the_monitor_to_list_it() {
    let caps = XG27UQ_CAPS.replace(" 95 96 97 98", "");
    let (mut m, _) = monitor("ROG XG27UQ", Some(&caps), XG27UQ_VALUES);
    let shown: Vec<_> = m.features(false).iter().map(|f| f.key).collect();
    assert!(shown.contains(&"crosshair") && !["crosshair-x", "crosshair-y", "timer-x", "timer-y"].iter().any(|k| shown.contains(k)), "{shown:?}");
}

#[test]
fn position_limits_are_reread_after_a_crosshair_or_fps_change() {
    for (key, value, position, code) in [("crosshair", "green-target", "crosshair-x", 0x95), ("crosshair", "red-dial", "crosshair-y", 0x96), ("fps-counter", "number", "timer-x", 0x97), ("timer", "30", "timer-y", 0x98)] {
        let (mut m, bus) = xg27uq();
        text(&mut m, position);
        set(&mut m, key, value);
        bus.lock().unwrap().values.get_mut(&code).unwrap().max = 5000;
        set(&mut m, position, "5000");
        assert_eq!(bus.lock().unwrap().sets.last(), Some(&(code, 5000)), "{position} after {key}");
    }
}

/// The monitor's reported limits and the furthest its own menu goes, from the reporter.
#[test]
fn a_dial_reaches_the_right_and_bottom_edge() {
    for (crosshair, x, y, end_x, end_y) in [("red-dial", 3722, 2042, 3774, 2094), ("green-dial", 3722, 2042, 3774, 2094), ("green-target", 3824, 2141, 3824, 2141)] {
        for (key, code, reported, end) in [("crosshair-x", 0x95, x, end_x), ("crosshair-y", 0x96, y, end_y)] {
            let (mut m, bus) = xg27uq();
            set(&mut m, "crosshair", crosshair);
            bus.lock().unwrap().values.insert(code, Vcp { current: 100, max: reported });
            assert_eq!(text(&mut m, key), format!("100 / {end}"), "{crosshair} {key}");
            set(&mut m, key, &end.to_string());
            assert_eq!(bus.lock().unwrap().sets.last(), Some(&(code, end)), "{crosshair} {key}");
            assert_eq!(text(&mut m, key), format!("{end} / {end}"), "{crosshair} {key}");
            let f = m.feature(key).unwrap();
            assert!(m.write(&f, &(end + 1).to_string(), false).is_err(), "{crosshair} {key} went past the edge");
            set(&mut m, key, "+100");
            assert_eq!(bus.lock().unwrap().sets.last(), Some(&(code, end)), "{crosshair} {key} stepped past the edge");
            // `raw` still shows what the monitor itself says.
            assert_eq!(m.get_vcp(code).unwrap().max, reported);
        }
    }
}

#[test]
fn slider_follows_a_crosshair_the_monitor_menu_moved_past_its_limit() {
    let (mut m, bus) = xg27uq();
    set(&mut m, "crosshair", "red-crosshair");
    bus.lock().unwrap().values.insert(0x95, Vcp { current: 3790, max: 3722 });
    assert_eq!(text(&mut m, "crosshair-x"), "3790 / 3790");
}
