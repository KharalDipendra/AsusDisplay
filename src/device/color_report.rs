//! Factory color calibration report fetcher, 0-alloc Sutherland-Hodgman gamut math,
//! and XSS-safe HTML/SVG exporter (`DisplayWidgetCenter.CalibrationReport`).

use std::fmt::{self, Write as _};
use std::fs;
use std::path::Path;

use serde::de::{self, Deserializer, Visitor};
use serde::{Deserialize, Serialize};

use crate::platform::config_dir;
use crate::protocol::Result;
use crate::transport::http;

const REPORT_ENDPOINT: &str = "https://proart-record.azurewebsites.net/api/factory_color_report";
const MAX_STACK_PTS: usize = 16;
pub const SRGB_PRIMARIES: [(f64, f64); 3] = [(0.64, 0.33), (0.30, 0.60), (0.15, 0.06)];

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct FactoryColorReport {
    pub model: String, pub serial: String, pub date: String, pub color_meter: String,
    pub srgb_gamma: f64, pub sdr_gamma: f64, pub srgb_cct: u32, pub srgb_coverage_pct: f64,
    pub srgb_primaries: [(f64, f64); 3], pub delta_e_values: Vec<f64>, pub delta_e_avg: f64,
    pub delta_e_max: f64, pub gray_cct: Vec<u32>, pub gamut_pass: bool, pub cct_pass: bool, pub gamma_pass: bool,
}

#[inline] fn finite(v: f64) -> f64 { if v.is_finite() { v } else { 0.0 } }
#[inline] fn all_finite(pts: &[(f64, f64)]) -> bool { pts.iter().all(|&(x, y)| x.is_finite() && y.is_finite()) }

pub fn xyz_to_xy(x: f64, y: f64, z: f64) -> (f64, f64) {
    let sum = x + y + z;
    if !(x.is_finite() && y.is_finite() && z.is_finite() && sum.is_finite()) || sum <= f64::EPSILON { (0.0, 0.0) } else { (x / sum, y / sum) }
}

#[inline]
fn signed_area(pts: &[(f64, f64)]) -> f64 {
    let (n, mut s) = (pts.len(), 0.0);
    for i in 0..n { let ((x1, y1), (x2, y2)) = (pts[i], pts[if i + 1 == n { 0 } else { i + 1 }]); s += x1 * y2 - x2 * y1; }
    s * 0.5
}

pub fn polygon_area(pts: &[(f64, f64)]) -> f64 { if pts.len() < 3 || !all_finite(pts) { 0.0 } else { finite(signed_area(pts).abs()) } }

#[inline(always)]
fn clip_one_edge(cp1: (f64, f64), cp2: (f64, f64), src: &[(f64, f64)], mut emit: impl FnMut((f64, f64))) {
    let (ex, ey, n1) = (cp2.0 - cp1.0, cp2.1 - cp1.1, cp1.0 * cp2.1 - cp1.1 * cp2.0);
    let ix = |s: (f64, f64), e: (f64, f64)| -> (f64, f64) {
        let (dp, n2) = ((s.0 - e.0, s.1 - e.1), s.0 * e.1 - s.1 * e.0);
        let d = ey * dp.0 - ex * dp.1;
        if !d.is_finite() || d.abs() < 1e-15 { return e; }
        let (x, y) = ((n1 * dp.0 + n2 * ex) / d, (n1 * dp.1 + n2 * ey) / d);
        if x.is_finite() && y.is_finite() { (x, y) } else { e }
    };
    let mut prev = src[src.len() - 1];
    let mut prev_in = ex * (prev.1 - cp1.1) - ey * (prev.0 - cp1.0) >= -1e-12;
    for &cur in src {
        let cur_in = ex * (cur.1 - cp1.1) - ey * (cur.0 - cp1.0) >= -1e-12;
        if cur_in { if !prev_in { emit(ix(prev, cur)); } emit(cur); } else if prev_in { emit(ix(prev, cur)); }
        (prev, prev_in) = (cur, cur_in);
    }
}

/// Zero-allocation stack `[(f64, f64); 16]` Sutherland-Hodgman polygon clipping ratio over `standard`.
pub fn gamut_coverage_ratio(standard: &[(f64, f64)], sample: &[(f64, f64)]) -> f64 {
    if standard.len() < 3 || sample.len() < 3 || !all_finite(standard) || !all_finite(sample) { return 0.0; }
    let (std_signed, std_area) = { let s = signed_area(standard); (s, s.abs()) };
    if !std_area.is_finite() || std_area <= f64::EPSILON { return 0.0; }
    if standard.len() + sample.len() <= MAX_STACK_PTS {
        let (mut clip, cl, mut a, mut b, mut len) = ([(0.0, 0.0); MAX_STACK_PTS], standard.len(), [(0.0, 0.0); MAX_STACK_PTS], [(0.0, 0.0); MAX_STACK_PTS], sample.len());
        clip[..cl].copy_from_slice(standard);
        if std_signed < 0.0 { clip[..cl].reverse(); }
        a[..len].copy_from_slice(sample);
        if signed_area(&a[..len]) < 0.0 { a[..len].reverse(); }
        let (mut src, mut dst) = (&mut a, &mut b);
        for i in 0..cl {
            if len == 0 { break; }
            let mut out = 0;
            clip_one_edge(clip[i], clip[if i + 1 == cl { 0 } else { i + 1 }], &src[..len], |pt| if out < MAX_STACK_PTS { dst[out] = pt; out += 1; });
            len = out; std::mem::swap(&mut src, &mut dst);
        }
        return if len < 3 { 0.0 } else { finite(signed_area(&src[..len]).abs() / std_area).max(0.0) };
    }
    let (mut clip, mut cur, mut next) = (standard.to_vec(), sample.to_vec(), Vec::new());
    if std_signed < 0.0 { clip.reverse(); }
    if signed_area(&cur) < 0.0 { cur.reverse(); }
    for i in 0..clip.len() { if cur.is_empty() { break; } next.clear(); clip_one_edge(clip[i], clip[(i + 1) % clip.len()], &cur, |pt| next.push(pt)); std::mem::swap(&mut cur, &mut next); }
    if cur.len() < 3 { 0.0 } else { finite(signed_area(&cur).abs() / std_area).max(0.0) }
}

macro_rules! de_any { ($name:ident -> $ty:ty, { $($m:item)* }) => {
    fn $name<'de, D: Deserializer<'de>>(d: D) -> std::result::Result<$ty, D::Error> {
        struct V;
        impl Visitor<'_> for V { type Value = $ty; fn expecting(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result { f.write_str("scalar or null") } $($m)* }
        d.deserialize_any(V)
    }
}; }
de_any!(de_str -> String, {
    fn visit_str<E: de::Error>(self, v: &str) -> std::result::Result<String, E> { Ok(v.into()) }
    fn visit_string<E: de::Error>(self, v: String) -> std::result::Result<String, E> { Ok(v) }
    fn visit_i64<E: de::Error>(self, v: i64) -> std::result::Result<String, E> { Ok(v.to_string()) }
    fn visit_u64<E: de::Error>(self, v: u64) -> std::result::Result<String, E> { Ok(v.to_string()) }
    fn visit_f64<E: de::Error>(self, v: f64) -> std::result::Result<String, E> { Ok(if v.is_finite() { v.to_string() } else { String::new() }) }
    fn visit_bool<E: de::Error>(self, v: bool) -> std::result::Result<String, E> { Ok(v.to_string()) }
    fn visit_unit<E: de::Error>(self) -> std::result::Result<String, E> { Ok(String::new()) }
});
de_any!(de_f64 -> f64, {
    fn visit_f64<E: de::Error>(self, v: f64) -> std::result::Result<f64, E> { Ok(finite(v)) }
    fn visit_i64<E: de::Error>(self, v: i64) -> std::result::Result<f64, E> { Ok(v as f64) }
    fn visit_u64<E: de::Error>(self, v: u64) -> std::result::Result<f64, E> { Ok(v as f64) }
    fn visit_str<E: de::Error>(self, v: &str) -> std::result::Result<f64, E> { Ok(v.trim().parse::<f64>().ok().map_or(0.0, finite)) }
    fn visit_unit<E: de::Error>(self) -> std::result::Result<f64, E> { Ok(0.0) }
});

macro_rules! raw_report { (str: [$($s:ident),*], f64: [$($n:ident),*]) => {
    #[derive(Deserialize)] struct RawReport { $(#[serde(default, deserialize_with = "de_str")] $s: String,)* $(#[serde(default, deserialize_with = "de_f64")] $n: f64,)* }
}; }
raw_report!(
    str: [model, ssn_color_calibration, start_time, color_meter_model, srgb_cct, srgb_delta_e],
    f64: [srgb_calibrated_gamma, sdr_gamma, srgb_color_11_x, srgb_color_11_y, srgb_color_11_z, srgb_color_15_x, srgb_color_15_y, srgb_color_15_z, srgb_color_19_x, srgb_color_19_y, srgb_color_19_z]
);

pub fn parse_report_json(json: &str) -> Result<FactoryColorReport> {
    let t = json.trim_start();
    let raw: RawReport = if t.starts_with('[') {
        let mut arr: Vec<RawReport> = serde_json::from_str(t).map_err(|e| format!("invalid color report JSON: {e}"))?;
        if arr.is_empty() { return Err("empty calibration report response".into()); }
        arr.swap_remove(0)
    } else if t.starts_with('{') { serde_json::from_str(t).map_err(|e| format!("invalid color report JSON: {e}"))? }
    else { return Err("unexpected color report format".into()); };
    let (srgb_primaries, ratio) = {
        let p = [xyz_to_xy(raw.srgb_color_11_x, raw.srgb_color_11_y, raw.srgb_color_11_z), xyz_to_xy(raw.srgb_color_15_x, raw.srgb_color_15_y, raw.srgb_color_15_z), xyz_to_xy(raw.srgb_color_19_x, raw.srgb_color_19_y, raw.srgb_color_19_z)];
        (p, gamut_coverage_ratio(&SRGB_PRIMARIES, &p))
    };
    let delta_e_values: Vec<f64> = raw.srgb_delta_e.split(',').filter_map(|s| s.trim().parse::<f64>().ok().filter(|v| v.is_finite() && *v >= 0.0)).collect();
    let delta_e_avg = if delta_e_values.is_empty() { 0.0 } else { finite(delta_e_values.iter().sum::<f64>() / delta_e_values.len() as f64) };
    let delta_e_max = delta_e_values.iter().copied().fold(0.0, f64::max);
    let gray_cct: Vec<u32> = raw.srgb_cct.split(',').filter_map(|s| s.trim().parse::<f64>().ok().filter(|v| v.is_finite() && *v >= 0.0)).map(|f| f.round().min(u32::MAX as f64) as u32).collect();
    let (srgb_cct, srgb_gamma, sdr_gamma) = (gray_cct.last().copied().unwrap_or(0), finite(raw.srgb_calibrated_gamma), finite(raw.sdr_gamma));
    Ok(FactoryColorReport {
        model: raw.model, serial: raw.ssn_color_calibration, date: raw.start_time, color_meter: raw.color_meter_model,
        srgb_gamma, sdr_gamma, srgb_cct, srgb_coverage_pct: (ratio * 100.0).clamp(0.0, 100.0), srgb_primaries,
        delta_e_values, delta_e_avg, delta_e_max, gray_cct,
        gamut_pass: ratio > 0.99, cct_pass: (6000..=7000).contains(&srgb_cct), gamma_pass: (2.0..=2.4).contains(&sdr_gamma),
    })
}

pub fn fetch_factory_report(serial: &str) -> Result<FactoryColorReport> {
    let serial = serial.trim();
    if serial.is_empty() { return Err("monitor serial number is unavailable".into()); }
    let key = std::env::var("ASUS_PROART_REPORT_KEY").ok()
        .or_else(|| fs::read_to_string(config_dir().join("proart_report_key.txt")).ok())
        .map(|k| k.trim().to_string()).filter(|k| !k.is_empty())
        .ok_or_else(|| "ASUS factory color report API key not configured; set ASUS_PROART_REPORT_KEY or save the key to proart_report_key.txt in the config folder".to_string())?;
    parse_report_json(&http::post_json(REPORT_ENDPOINT, &serde_json::json!({ "ssn": [serial] }).to_string(), &[("x-functions-key", key.as_str())], 15)?)
}

fn html_escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for ch in s.chars() { match ch { '&' => out.push_str("&amp;"), '<' => out.push_str("&lt;"), '>' => out.push_str("&gt;"), '"' => out.push_str("&quot;"), '\'' => out.push_str("&#x27;"), _ => out.push(ch) } }
    out
}

pub fn render_html_report(r: &FactoryColorReport) -> String {
    let st = |ok: bool| if ok { "PASS" } else { "CHECK" };
    let (mx, my) = (|x: f64| 30.0 + finite(x).clamp(0.0, 0.8) / 0.8 * 240.0, |y: f64| 270.0 - finite(y).clamp(0.0, 0.9) / 0.9 * 240.0);
    let pts = |p: &[(f64, f64); 3]| format!("{:.1},{:.1} {:.1},{:.1} {:.1},{:.1}", mx(p[0].0), my(p[0].1), mx(p[1].0), my(p[1].1), mx(p[2].0), my(p[2].1));
    let (mut de_bars, n) = (String::new(), r.delta_e_values.len());
    if n > 0 {
        let slot = 520.0 / n as f64;
        let gap = if n <= 1 { 0.0 } else { (slot * 0.2).min(2.0) };
        let bar_w = (slot - gap).min(18.0);
        for (i, &de) in r.delta_e_values.iter().enumerate() {
            let val = finite(de).clamp(0.0, 5.0);
            let h = (val / 5.0) * 140.0;
            let _ = write!(de_bars, r#"<rect x="{:.2}" y="{:.2}" width="{bar_w:.2}" height="{h:.2}" fill="{}" rx="2"/>"#, 20.0 + i as f64 * (bar_w + gap), 160.0 - h, if val <= 2.0 { "#9ccfd8" } else { "#eb6f92" });
        }
    }
    format!(
        r##"<!doctype html><html lang="en"><head><meta charset="utf-8"><title>ASUS Color Calibration Report — {model}</title>
<style>body{{font-family:system-ui,sans-serif;max-width:900px;margin:2rem auto;padding:0 1.5rem;color:#1f2328;background:#fff}}.grid{{display:grid;grid-template-columns:repeat(auto-fit,minmax(180px,1fr));gap:12px;margin:16px 0}}.card{{border:1px solid #d0d7de;border-radius:8px;padding:12px}}.label{{font-size:12px;color:#57606a}}.val{{font-size:20px;font-weight:600;margin-top:4px}}svg{{border:1px solid #d0d7de;border-radius:8px;background:#0f1117;margin-top:8px}}@media print{{body{{margin:0}}}}</style></head><body>
<h1>Factory Color Calibration Report</h1><p><strong>Model:</strong> {model} &nbsp;|&nbsp; <strong>Serial:</strong> {serial} &nbsp;|&nbsp; <strong>Date:</strong> {date} &nbsp;|&nbsp; <strong>Meter:</strong> {meter}</p>
<div class="grid"><div class="card"><div class="label">sRGB Coverage ({g_ok})</div><div class="val">{cov:.2}%</div></div><div class="card"><div class="label">Delta-E Avg / Max</div><div class="val">{de_avg:.2} / {de_max:.2}</div></div><div class="card"><div class="label">Color Temp ({c_ok})</div><div class="val">{cct} K</div></div><div class="card"><div class="label">sRGB / SDR Gamma ({gm_ok})</div><div class="val">{sg:.2} / {dr:.2}</div></div></div>
<h2>CIE 1931 Gamut Comparison</h2><svg width="300" height="300" viewBox="0 0 300 300"><polygon points="{std_pts}" fill="none" stroke="#9ccfd8" stroke-width="2" stroke-dasharray="4 3"/><polygon points="{smp_pts}" fill="rgba(196,167,231,0.3)" stroke="#c4a7e7" stroke-width="2"/></svg>
<h2>Delta-E Color Accuracy</h2><svg width="560" height="180" viewBox="0 0 560 180"><line x1="20" y1="104" x2="540" y2="104" stroke="#f6c177" stroke-dasharray="4 3"/>{de_bars}</svg></body></html>"##,
        model = html_escape(&r.model), serial = html_escape(&r.serial), date = html_escape(&r.date), meter = html_escape(&r.color_meter),
        g_ok = st(r.gamut_pass), cov = finite(r.srgb_coverage_pct), de_avg = finite(r.delta_e_avg), de_max = finite(r.delta_e_max),
        c_ok = st(r.cct_pass), cct = r.srgb_cct, gm_ok = st(r.gamma_pass), sg = finite(r.srgb_gamma), dr = finite(r.sdr_gamma),
        std_pts = pts(&SRGB_PRIMARIES), smp_pts = pts(&r.srgb_primaries),
    )
}

pub fn save_html_report(report: &FactoryColorReport, path: &Path) -> Result<()> {
    if let Some(parent) = path.parent().filter(|p| !p.as_os_str().is_empty()) { fs::create_dir_all(parent).map_err(|e| format!("{}: {e}", parent.display()))?; }
    fs::write(path, render_html_report(report)).map_err(|e| format!("{}: {e}", path.display()))
}
