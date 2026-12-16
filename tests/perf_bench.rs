//! Release performance & allocation benchmark suite (`#[ignore]`).
//! Run with:
//!   `cargo test --release --test perf_bench -- --ignored --nocapture --test-threads=1`

use std::alloc::{GlobalAlloc, Layout, System};
use std::collections::HashMap;
use std::hint::black_box;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Instant;

use asusdisplay::automation::appsync::{AppRule, AppSyncConfig, match_active_rule};
use asusdisplay::automation::multiframe::layout_zones;
use asusdisplay::automation::profiles::{apply_profile, capture_profile};
use asusdisplay::automation::schedule::{ScheduleConfig, ScheduleEntry, active_entry};
use asusdisplay::device::color_report::{
    SRGB_PRIMARIES, gamut_coverage_ratio, parse_report_json,
};
use asusdisplay::device::monitor::Monitor;
use asusdisplay::platform::config_dir;
use asusdisplay::platform::os_controls::ScreenRect;
use asusdisplay::platform::report::generate_device_report;
use asusdisplay::protocol::caps::Capabilities;
use asusdisplay::protocol::catalog::{Kind, ProductLine};
use asusdisplay::protocol::edid::Edid;
use asusdisplay::protocol::{Result as CoreResult, Vcp};
use asusdisplay::transport::Ddc;
use asusdisplay::update::sha256_hex;

struct CountingAlloc;

static ALLOC_COUNT: AtomicUsize = AtomicUsize::new(0);
static ALLOC_BYTES: AtomicUsize = AtomicUsize::new(0);

// SAFETY: forwards all allocations directly to `std::alloc::System` while recording
// relaxed atomic counters with zero locks or allocations inside the allocator itself.
unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        ALLOC_COUNT.fetch_add(1, Ordering::Relaxed);
        ALLOC_BYTES.fetch_add(layout.size(), Ordering::Relaxed);
        unsafe { System.alloc(layout) }
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        unsafe { System.dealloc(ptr, layout) }
    }

    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        ALLOC_COUNT.fetch_add(1, Ordering::Relaxed);
        if new_size > layout.size() {
            ALLOC_BYTES.fetch_add(new_size - layout.size(), Ordering::Relaxed);
        }
        unsafe { System.realloc(ptr, layout, new_size) }
    }
}

#[global_allocator]
static GLOBAL: CountingAlloc = CountingAlloc;

fn measure_allocs<R>(mut f: impl FnMut() -> R) -> (usize, usize) {
    let before_c = ALLOC_COUNT.load(Ordering::Relaxed);
    let before_b = ALLOC_BYTES.load(Ordering::Relaxed);
    let r = black_box(f());
    let after_c = ALLOC_COUNT.load(Ordering::Relaxed);
    let after_b = ALLOC_BYTES.load(Ordering::Relaxed);
    drop(r);
    (after_c.saturating_sub(before_c), after_b.saturating_sub(before_b))
}

fn bench_cpu<R>(name: &str, iters_per_sample: usize, mut f: impl FnMut() -> R) {
    // Warmup to stabilize caches & CPU frequency.
    for _ in 0..iters_per_sample.clamp(3, 64) {
        black_box(f());
    }
    let (allocs, bytes) = measure_allocs(&mut f);

    const SAMPLES: usize = 11;
    let mut ns_samples = [0.0f64; SAMPLES];
    for slot in &mut ns_samples {
        let start = Instant::now();
        for _ in 0..iters_per_sample {
            black_box(f());
        }
        *slot = start.elapsed().as_nanos() as f64 / iters_per_sample as f64;
    }
    ns_samples.sort_by(|a, b| a.total_cmp(b));
    let median_ns = ns_samples[SAMPLES / 2];
    println!(
        "BENCH_JSON {{\"name\":\"{name}\",\"median_ns\":{median_ns:.2},\"allocs\":{allocs},\"bytes\":{bytes}}}"
    );
}

const XG27_CAPS: &str = "(prot(monitor)type(LCD)model(XG27ACDMS)cmds(01 02 03 07 0C E3 F3)vcp(04 08 0B 0C 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 5F(0005) 60(11 0F 1A) 61(01 02) 72 87 8A C0 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) DC(0000 0100 0200 01 02 04 05 06 07 08 09 0A) DD(00 01) E1(00 01) E2(0000 0100 00 01 02 03 04) E3(00 07 08 09 0a 0b 0c 0d 0e 0f) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6 E7(00 01) E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(00 01) EE EF F2 F3(FE) F4(00 01 02 03 04 05) F5 F6 F7 F8(00 02 04 08) F9 FA FB FC(0C1F) FD(7879) FF)mswhql(1)asset_eep(40)mccs_ver(2.5))";

#[derive(Default)]
struct DdcStats {
    gets: usize,
    sets: usize,
}

struct BenchDdc {
    values: HashMap<u8, Vcp>,
    stats: Arc<Mutex<DdcStats>>,
}

impl Ddc for BenchDdc {
    fn get(&mut self, code: u8) -> CoreResult<Vcp> {
        self.stats.lock().unwrap().gets += 1;
        self.values
            .get(&code)
            .copied()
            .ok_or_else(|| format!("0x{code:02X} unsupported"))
    }

    fn set(&mut self, code: u8, value: u16) -> CoreResult<()> {
        self.stats.lock().unwrap().sets += 1;
        if let Some(v) = self.values.get_mut(&code) {
            v.current = value;
            Ok(())
        } else {
            self.values.insert(code, Vcp { current: value, max: value.max(100) });
            Ok(())
        }
    }

    fn capabilities(&mut self) -> CoreResult<String> {
        Ok(XG27_CAPS.to_string())
    }
}

fn xg27_bench_monitor() -> (Monitor, Arc<Mutex<DdcStats>>) {
    let stats = Arc::new(Mutex::new(DdcStats::default()));
    let mut values: HashMap<u8, Vcp> = [
        (0x10, 70, 100),
        (0x12, 80, 100),
        (0x14, 0x0B, 0x0B),
        (0x16, 50, 100),
        (0x18, 50, 100),
        (0x1A, 50, 100),
        (0x60, 0x0F, 0x1A),
        (0x62, 50, 100),
        (0x72, 0x7800, 0xA000),
        (0x87, 50, 100),
        (0x8A, 50, 100),
        (0xC0, 120, 65535),
        (0xCC, 2, 39),
        (0xD6, 1, 5),
        (0xDC, 4, 10),
        (0xE1, 0, 1),
        (0xE2, 0, 0x0104),
        (0xE3, 0, 15),
        (0xE4, 0, 5),
        (0xE5, 0, 4),
        (0xE6, 0, 4),
        (0xE7, 0, 1),
        (0xEA, 0, 2),
        (0xEC, 0, 1),
        (0xEE, 0, 1),
        (0xEF, 0xB1, 0x0217),
        (0xF2, 0, 10),
        (0xF3, 0xFE, 0xFE),
        (0xF4, 0, 7),
        (0xF5, 0x110F, 0xFFFF),
        (0xF6, 0x0404, 0xFFFF),
        (0xF8, 4, 8),
        (0xF9, 1, 3),
        (0xFB, 0x0302, 0xFFFF),
        (0xFD, 0x7869, 0x7879),
        (0xFF, 0x30, 102),
    ]
    .into_iter()
    .map(|(c, cur, max)| (c, Vcp { current: cur, max }))
    .collect();
    // Populate remaining vendor scan range 0xE0..=0xFE so device report reflects real hardware.
    for extra in [0xE9u8, 0xF7, 0xFA, 0xFC] {
        values.entry(extra).or_insert(Vcp { current: 0, max: 100 });
    }
    let edid = Edid {
        manufacturer: "AUS".into(),
        name: Some("XG27ACDMS".into()),
        serial: Some("S123456".into()),
    };
    let mon = Monitor::new(
        Box::new(BenchDdc { values, stats: Arc::clone(&stats) }),
        "bench-i2c".into(),
        Some("DP-1".into()),
        Some(edid),
        None,
    );
    (mon, stats)
}

#[test]
#[ignore]
fn run_all_benchmarks() {
    // 1. caps_parse
    bench_cpu("caps_parse", 2_000, || Capabilities::parse(black_box(XG27_CAPS)));

    // 2. caps_lookup_40
    let parsed_caps = Capabilities::parse(XG27_CAPS);
    let lookup_codes: [u8; 40] = [
        0x10, 0x12, 0x14, 0x16, 0x18, 0x1A, 0x59, 0x60, 0x62, 0x72,
        0x79, 0x87, 0x8A, 0x90, 0xAA, 0xC0, 0xCC, 0xD5, 0xD6, 0xD8,
        0xD9, 0xDC, 0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7,
        0xE8, 0xEA, 0xEB, 0xEC, 0xED, 0xEF, 0xF3, 0xF5, 0xFD, 0xFF,
    ];
    bench_cpu("caps_lookup_40", 50_000, || {
        let mut hits = 0usize;
        for &c in black_box(&lookup_codes) {
            if parsed_caps.values(c).is_some() {
                hits += 1;
            }
        }
        hits
    });

    // 3. product_line_from_model (4 models matching baseline 33 bytes)
    let models = ["XG27ACDMS", "PA32UCXR", "VG27AQL1A", "VA24EHE"];
    bench_cpu("product_line_from_model", 100_000, || {
        let mut acc = 0usize;
        for &m in black_box(&models) {
            acc += ProductLine::from_model(m) as usize;
        }
        acc
    });

    // 4. edid_parse
    let mut edid_raw = [0u8; 128];
    edid_raw[..8].copy_from_slice(&[0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00]);
    edid_raw[8..10].copy_from_slice(&((1u16 << 10) | (21 << 5) | 19).to_be_bytes());
    for (offset, tag, text) in [
        (54, 0xFC, "XG27ACDMS\n   "),
        (72, 0xFF, "SERIAL123\n   "),
        (90, 0xFD, "RANGE_LIMIT\n "),
        (108, 0xFE, "UNSPECIFIED\n "),
    ] {
        edid_raw[offset + 3] = tag;
        edid_raw[offset + 5..offset + 18].copy_from_slice(text.as_bytes());
    }
    bench_cpu("edid_parse", 20_000, || Edid::parse(black_box(&edid_raw)));

    // 5. appsync_match_25x300
    let appsync_cfg = AppSyncConfig {
        enabled: true,
        rules: (0..25)
            .map(|i| AppRule {
                id: format!("rule-{i}"),
                name: format!("App {i}"),
                process_match: if i == 24 { "target_game_299.exe".into() } else { format!("nomatch_app_{i}.exe") },
                target_mode: Some(5),
                target_profile: None,
                monitor: None,
                enabled: true,
            })
            .collect(),
        ..Default::default()
    };
    let procs: Vec<String> = (0..300)
        .map(|i| if i == 299 { "Target_Game_299.exe".into() } else { format!("background_worker_{i:03}.exe") })
        .collect();
    bench_cpu("appsync_match_25x300", 500, || {
        match_active_rule(black_box(&appsync_cfg), black_box(&procs)).map(|r| r.id.as_str())
    });

    // 6. color_gamut_ratio
    let sample_tri = [(0.65, 0.32), (0.29, 0.61), (0.14, 0.05)];
    bench_cpu("color_gamut_ratio", 50_000, || {
        gamut_coverage_ratio(black_box(&SRGB_PRIMARIES), black_box(&sample_tri))
    });

    // 7. color_parse_json
    let color_json = r#"[{
        "model": "PA32UCXR",
        "ssn_color_calibration": "S123456",
        "color_meter_model": "CA-410",
        "start_time": "20260115103000",
        "sdr_gamma": "2.21",
        "srgb_calibrated_gamma": "2.20",
        "srgb_cct": "6480,6502,6505",
        "srgb_delta_e": "0.42,0.85,1.10,0.65,0.92,0.77",
        "srgb_color_11_x": 0.4124, "srgb_color_11_y": 0.2126, "srgb_color_11_z": 0.0193,
        "srgb_color_15_x": 0.3576, "srgb_color_15_y": 0.7152, "srgb_color_15_z": 0.1192,
        "srgb_color_19_x": 0.1805, "srgb_color_19_y": 0.0722, "srgb_color_19_z": 0.9505
    }]"#;
    bench_cpu("color_parse_json", 5_000, || parse_report_json(black_box(color_json)).ok());

    // 8. schedule_active_24
    let sched_cfg = ScheduleConfig {
        enabled: true,
        target_monitor: None,
        entries: (0..24u8)
            .map(|h| ScheduleEntry {
                id: format!("h-{h}"),
                name: format!("Hour {h}"),
                hour: h,
                minute: 15,
                target_brightness: Some(50),
                target_profile: None,
                enabled: true,
            })
            .collect(),
    };
    bench_cpu("schedule_active_24", 100_000, || {
        active_entry(black_box(&sched_cfg), black_box(14), black_box(30)).map(|e| e.id.as_str())
    });

    // 9. multiframe_all_13
    let wa = ScreenRect { x: 0, y: 0, width: 3440, height: 1440 };
    bench_cpu("multiframe_all_13", 10_000, || {
        let mut total = 0usize;
        for id in 1..=13u8 {
            total += layout_zones(id, black_box(wa)).len();
        }
        total
    });

    // 10. config_dir
    bench_cpu("config_dir", 20_000, config_dir);

    // 11. monitor_feature_lookup
    let (mut mon, _) = xg27_bench_monitor();
    let _ = mon.features(false);
    bench_cpu("monitor_feature_lookup", 50_000, || {
        mon.feature(black_box("uniform-brightness"))
    });

    // 12. monitor_features_supported
    bench_cpu("monitor_features_supported", 5_000, || mon.features(false));

    // 13. monitor_read_all_cached
    let supported_readable: Vec<_> = mon
        .features(false)
        .into_iter()
        .filter(|f| f.kind != Kind::Action)
        .collect();
    bench_cpu("monitor_read_all_cached", 2_000, || {
        let mut cache = HashMap::new();
        let mut ok_count = 0usize;
        for f in &supported_readable {
            if mon.read_cached(f, &mut cache).is_ok() {
                ok_count += 1;
            }
        }
        ok_count
    });

    // 14. ddc_slider_drag_50 (50 consecutive absolute brightness writes)
    {
        let (mut m, stats) = xg27_bench_monitor();
        let br = m.feature("brightness").unwrap();
        stats.lock().unwrap().gets = 0;
        stats.lock().unwrap().sets = 0;
        for step in 1..=50u16 {
            let s = step.to_string();
            m.write(&br, &s, false).unwrap();
        }
        let st = stats.lock().unwrap();
        let sim_hw_ms = (st.gets + st.sets) as f64 * 55.0;
        println!(
            "BENCH_JSON {{\"name\":\"ddc_slider_drag_50\",\"ddc_gets\":{},\"ddc_sets\":{},\"sim_hw_ms\":{sim_hw_ms:.1}}}",
            st.gets, st.sets
        );
    }

    // 15. ddc_toggle_burst_5 (5 simultaneous 0xFD toggle changes coalesced via write_toggles_batch)
    {
        let (mut m, stats) = xg27_bench_monitor();
        let _ = m.features(false);
        stats.lock().unwrap().gets = 0;
        stats.lock().unwrap().sets = 0;
        let toggles = [
            (0x0001u16, true),
            (0x0008, true),
            (0x0020, false),
            (0x0040, true),
            (0x0800, false),
        ];
        m.write_toggles_batch(&toggles).unwrap();
        let st = stats.lock().unwrap();
        let sim_hw_ms = (st.gets + st.sets) as f64 * 55.0;
        println!(
            "BENCH_JSON {{\"name\":\"ddc_toggle_burst_5\",\"ddc_gets\":{},\"ddc_sets\":{},\"sim_hw_ms\":{sim_hw_ms:.1}}}",
            st.gets, st.sets
        );
    }

    // 16. ddc_profile_reapply_same_mode (with real sleeps enabled!)
    {
        let (mut m, stats) = xg27_bench_monitor();
        let mut prof = capture_profile(&mut m, "SameMode").unwrap();
        prof.vcp_values.insert("0x10".into(), 70);
        prof.vcp_values.insert("0x12".into(), 85);
        stats.lock().unwrap().gets = 0;
        stats.lock().unwrap().sets = 0;
        let t0 = Instant::now();
        let _ = apply_profile(&mut m, &prof).unwrap();
        let sleep_ms = t0.elapsed().as_secs_f64() * 1000.0;
        let st = stats.lock().unwrap();
        let sim_hw_ms = (st.gets + st.sets) as f64 * 55.0 + sleep_ms;
        println!(
            "BENCH_JSON {{\"name\":\"ddc_profile_reapply_same_mode\",\"ddc_gets\":{},\"ddc_sets\":{},\"sleep_ms\":{sleep_ms:.1},\"sim_hw_ms\":{sim_hw_ms:.1}}}",
            st.gets, st.sets
        );
    }

    // 17. ddc_device_report
    {
        let (mut m, stats) = xg27_bench_monitor();
        stats.lock().unwrap().gets = 0;
        stats.lock().unwrap().sets = 0;
        let report = generate_device_report(&mut m);
        assert!(report.contains("XG27ACDMS"));
        let st = stats.lock().unwrap();
        let sim_hw_ms = (st.gets + st.sets) as f64 * 55.0;
        println!(
            "BENCH_JSON {{\"name\":\"ddc_device_report\",\"ddc_gets\":{},\"ddc_sets\":{},\"sim_hw_ms\":{sim_hw_ms:.1}}}",
            st.gets, st.sets
        );
    }

    // 18. sha256_4mb
    let buf_4mb: Vec<u8> = (0usize..(4 * 1024 * 1024))
        .map(|i| ((i.wrapping_mul(31)) & 0xFF) as u8)
        .collect();
    bench_cpu("sha256_4mb", 5, || sha256_hex(black_box(&buf_4mb)));
}
