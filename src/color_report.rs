//! Factory color calibration report fetcher, Sutherland-Hodgman gamut math, and HTML/SVG exporter
//! ported from `DisplayWidgetCenter.CalibrationReport` & `AsusDisplayMath`.

use std::fmt::Write as _;
use std::fs;
use std::path::Path;

use serde::{Deserialize, Serialize};
use serde_json::Value;

use crate::{Result, http};

const REPORT_ENDPOINT: &str = "https://proart-record.azurewebsites.net/api/factory_color_report";

/// Standard CIE 1931 sRGB primaries: Red (0.64, 0.33), Green (0.30, 0.60), Blue (0.15, 0.06).
pub const SRGB_PRIMARIES: [(f64, f64); 3] = [(0.64, 0.33), (0.30, 0.60), (0.15, 0.06)];

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct FactoryColorReport {
    pub model: String,
    pub serial: String,
    pub date: String,
    pub color_meter: String,
    pub srgb_gamma: f64,
    pub sdr_gamma: f64,
    pub srgb_cct: u32,
    pub srgb_coverage_pct: f64,
    pub srgb_primaries: [(f64, f64); 3],
    pub delta_e_values: Vec<f64>,
    pub delta_e_avg: f64,
    pub delta_e_max: f64,
    pub gray_cct: Vec<u32>,
    pub gamut_pass: bool,
    pub cct_pass: bool,
    pub gamma_pass: bool,
}

pub fn xyz_to_xy(x: f64, y: f64, z: f64) -> (f64, f64) {
    let sum = x + y + z;
    if sum <= f64::EPSILON { (0.0, 0.0) } else { (x / sum, y / sum) }
}

pub fn polygon_area(pts: &[(f64, f64)]) -> f64 {
    if pts.len() < 3 {
        return 0.0;
    }
    let mut sum = 0.0;
    for i in 0..pts.len() {
        let (x1, y1) = pts[i];
        let (x2, y2) = pts[(i + 1) % pts.len()];
        sum += x1 * y2 - x2 * y1;
    }
    sum.abs() * 0.5
}

fn signed_area(pts: &[(f64, f64)]) -> f64 {
    let mut sum = 0.0;
    for i in 0..pts.len() {
        let (x1, y1) = pts[i];
        let (x2, y2) = pts[(i + 1) % pts.len()];
        sum += x1 * y2 - x2 * y1;
    }
    sum * 0.5
}

/// Sutherland-Hodgman convex polygon clipping + ratio over `standard` (`AsusDisplayMath::getCoveragePercentage`).
pub fn gamut_coverage_ratio(standard: &[(f64, f64)], sample: &[(f64, f64)]) -> f64 {
    let std_area = polygon_area(standard);
    if std_area <= f64::EPSILON || sample.len() < 3 {
        return 0.0;
    }
    // Ensure CCW orientation for left-half-plane inside tests.
    let mut clip = standard.to_vec();
    if signed_area(&clip) < 0.0 {
        clip.reverse();
    }
    let mut output = sample.to_vec();
    if signed_area(&output) < 0.0 {
        output.reverse();
    }

    for i in 0..clip.len() {
        let cp1 = clip[i];
        let cp2 = clip[(i + 1) % clip.len()];
        let input = std::mem::take(&mut output);
        if input.is_empty() {
            break;
        }
        let inside = |p: (f64, f64)| -> bool {
            (cp2.0 - cp1.0) * (p.1 - cp1.1) - (cp2.1 - cp1.1) * (p.0 - cp1.0) >= -1e-12
        };
        let intersect = |s: (f64, f64), e: (f64, f64)| -> (f64, f64) {
            let dc = (cp1.0 - cp2.0, cp1.1 - cp2.1);
            let dp = (s.0 - e.0, s.1 - e.1);
            let n1 = cp1.0 * cp2.1 - cp1.1 * cp2.0;
            let n2 = s.0 * e.1 - s.1 * e.0;
            let denom = dc.0 * dp.1 - dc.1 * dp.0;
            if denom.abs() < 1e-15 {
                e
            } else {
                ((n1 * dp.0 - n2 * dc.0) / denom, (n1 * dp.1 - n2 * dc.1) / denom)
            }
        };

        let mut prev = *input.last().unwrap();
        for &cur in &input {
            if inside(cur) {
                if !inside(prev) {
                    output.push(intersect(prev, cur));
                }
                output.push(cur);
            } else if inside(prev) {
                output.push(intersect(prev, cur));
            }
            prev = cur;
        }
    }

    polygon_area(&output) / std_area
}

fn j_str(obj: &Value, key: &str) -> String {
    obj.get(key)
        .and_then(|v| v.as_str().map(str::to_string).or_else(|| Some(v.to_string())))
        .unwrap_or_default()
}

fn j_f64(obj: &Value, key: &str) -> f64 {
    obj.get(key)
        .and_then(|v| v.as_f64().or_else(|| v.as_str()?.trim().parse::<f64>().ok()))
        .unwrap_or(0.0)
}

pub fn parse_report_json(json: &str) -> Result<FactoryColorReport> {
    let val: Value = serde_json::from_str(json).map_err(|e| format!("invalid color report JSON: {e}"))?;
    let entry = match &val {
        Value::Array(arr) => arr.first().ok_or_else(|| "empty calibration report response".to_string())?,
        obj @ Value::Object(_) => obj,
        _ => return Err("unexpected color report format".into()),
    };

    let r = xyz_to_xy(j_f64(entry, "srgb_color_11_x"), j_f64(entry, "srgb_color_11_y"), j_f64(entry, "srgb_color_11_z"));
    let g = xyz_to_xy(j_f64(entry, "srgb_color_15_x"), j_f64(entry, "srgb_color_15_y"), j_f64(entry, "srgb_color_15_z"));
    let b = xyz_to_xy(j_f64(entry, "srgb_color_19_x"), j_f64(entry, "srgb_color_19_y"), j_f64(entry, "srgb_color_19_z"));
    let srgb_primaries = [r, g, b];
    let ratio = gamut_coverage_ratio(&SRGB_PRIMARIES, &srgb_primaries);

    let delta_e_values: Vec<f64> = j_str(entry, "srgb_delta_e")
        .split(',')
        .filter(|s| !s.trim().is_empty())
        .filter_map(|s| s.trim().parse::<f64>().ok())
        .collect();
    let delta_e_avg = if delta_e_values.is_empty() {
        0.0
    } else {
        delta_e_values.iter().sum::<f64>() / delta_e_values.len() as f64
    };
    let delta_e_max = delta_e_values.iter().copied().fold(0.0, f64::max);

    let gray_cct: Vec<u32> = j_str(entry, "srgb_cct")
        .split(',')
        .filter(|s| !s.trim().is_empty())
        .filter_map(|s| s.trim().parse::<f64>().ok().map(|f| f.round() as u32))
        .collect();
    let srgb_cct = gray_cct.last().copied().unwrap_or(0);
    let srgb_gamma = j_f64(entry, "srgb_calibrated_gamma");
    let sdr_gamma = j_f64(entry, "sdr_gamma");

    Ok(FactoryColorReport {
        model: j_str(entry, "model"),
        serial: j_str(entry, "ssn_color_calibration"),
        date: j_str(entry, "start_time"),
        color_meter: j_str(entry, "color_meter_model"),
        srgb_gamma,
        sdr_gamma,
        srgb_cct,
        srgb_coverage_pct: (ratio * 100.0).min(100.0),
        srgb_primaries,
        delta_e_values,
        delta_e_avg,
        delta_e_max,
        gray_cct,
        gamut_pass: ratio > 0.99,
        cct_pass: (6000..=7000).contains(&srgb_cct),
        gamma_pass: (2.0..=2.4).contains(&sdr_gamma),
    })
}

fn resolve_function_key() -> Option<String> {
    if let Ok(k) = std::env::var("ASUS_PROART_REPORT_KEY") {
        let trimmed = k.trim();
        if !trimmed.is_empty() {
            return Some(trimmed.to_string());
        }
    }
    let key_file = crate::config_dir().join("proart_report_key.txt");
    if let Ok(k) = fs::read_to_string(key_file) {
        let trimmed = k.trim();
        if !trimmed.is_empty() {
            return Some(trimmed.to_string());
        }
    }
    None
}

pub fn fetch_factory_report(serial: &str) -> Result<FactoryColorReport> {
    let serial = serial.trim();
    if serial.is_empty() {
        return Err("monitor serial number is unavailable".into());
    }
    let key = resolve_function_key().ok_or_else(|| {
        "ASUS factory color report API key not configured; set ASUS_PROART_REPORT_KEY or save the key to proart_report_key.txt in the config folder".to_string()
    })?;
    let body = serde_json::json!({ "ssn": [serial] }).to_string();
    let resp = http::post_json(REPORT_ENDPOINT, &body, &[("x-functions-key", key.as_str())], 15)?;
    parse_report_json(&resp)
}

/// Renders a self-contained printable HTML + SVG factory calibration report.
pub fn render_html_report(r: &FactoryColorReport) -> String {
    let status = |ok: bool| if ok { "PASS" } else { "CHECK" };
    let map_x = |x: f64| 30.0 + x.clamp(0.0, 0.8) / 0.8 * 240.0;
    let map_y = |y: f64| 270.0 - y.clamp(0.0, 0.9) / 0.9 * 240.0;
    let pts = |p: &[(f64, f64); 3]| -> String {
        p.iter().map(|&(x, y)| format!("{:.1},{:.1}", map_x(x), map_y(y))).collect::<Vec<_>>().join(" ")
    };

    let mut de_bars = String::new();
    let bar_w = if r.delta_e_values.is_empty() { 8.0 } else { (480.0 / r.delta_e_values.len() as f64).min(18.0) };
    for (i, &de) in r.delta_e_values.iter().enumerate() {
        let h = (de.clamp(0.0, 5.0) / 5.0) * 140.0;
        let x = 20.0 + i as f64 * (bar_w + 2.0);
        let y = 160.0 - h;
        let color = if de <= 2.0 { "#9ccfd8" } else { "#eb6f92" };
        let _ = write!(de_bars, r#"<rect x="{x:.1}" y="{y:.1}" width="{bar_w:.1}" height="{h:.1}" fill="{color}" rx="2"/>"#);
    }

    format!(
        r##"<!doctype html>
<html lang="en">
<head><meta charset="utf-8"><title>ASUS Color Calibration Report — {model}</title>
<style>
body{{font-family:system-ui,sans-serif;max-width:900px;margin:2rem auto;padding:0 1.5rem;color:#1f2328;background:#fff}}
.grid{{display:grid;grid-template-columns:repeat(auto-fit,minmax(180px,1fr));gap:12px;margin:16px 0}}
.card{{border:1px solid #d0d7de;border-radius:8px;padding:12px}}
.label{{font-size:12px;color:#57606a}} .val{{font-size:20px;font-weight:600;margin-top:4px}}
svg{{border:1px solid #d0d7de;border-radius:8px;background:#0f1117;margin-top:8px}}
@media print{{body{{margin:0}}}}
</style></head>
<body>
<h1>Factory Color Calibration Report</h1>
<p><strong>Model:</strong> {model} &nbsp;|&nbsp; <strong>Serial:</strong> {serial} &nbsp;|&nbsp; <strong>Date:</strong> {date} &nbsp;|&nbsp; <strong>Meter:</strong> {meter}</p>
<div class="grid">
  <div class="card"><div class="label">sRGB Coverage ({g_ok})</div><div class="val">{cov:.2}%</div></div>
  <div class="card"><div class="label">Delta-E Avg / Max</div><div class="val">{de_avg:.2} / {de_max:.2}</div></div>
  <div class="card"><div class="label">Color Temp ({c_ok})</div><div class="val">{cct} K</div></div>
  <div class="card"><div class="label">sRGB / SDR Gamma ({gm_ok})</div><div class="val">{sg:.2} / {dr:.2}</div></div>
</div>
<h2>CIE 1931 Gamut Comparison</h2>
<svg width="300" height="300" viewBox="0 0 300 300">
  <polygon points="{std_pts}" fill="none" stroke="#9ccfd8" stroke-width="2" stroke-dasharray="4 3"/>
  <polygon points="{smp_pts}" fill="rgba(196,167,231,0.3)" stroke="#c4a7e7" stroke-width="2"/>
</svg>
<h2>Delta-E Color Accuracy</h2>
<svg width="560" height="180" viewBox="0 0 560 180">
  <line x1="20" y1="104" x2="540" y2="104" stroke="#f6c177" stroke-dasharray="4 3"/>
  {de_bars}
</svg>
</body></html>"##,
        model = r.model,
        serial = r.serial,
        date = r.date,
        meter = r.color_meter,
        g_ok = status(r.gamut_pass),
        cov = r.srgb_coverage_pct,
        de_avg = r.delta_e_avg,
        de_max = r.delta_e_max,
        c_ok = status(r.cct_pass),
        cct = r.srgb_cct,
        gm_ok = status(r.gamma_pass),
        sg = r.srgb_gamma,
        dr = r.sdr_gamma,
        std_pts = pts(&SRGB_PRIMARIES),
        smp_pts = pts(&r.srgb_primaries),
    )
}

pub fn save_html_report(report: &FactoryColorReport, path: &Path) -> Result<()> {
    if let Some(parent) = path.parent().filter(|p| !p.as_os_str().is_empty()) {
        fs::create_dir_all(parent).map_err(|e| format!("{}: {e}", parent.display()))?;
    }
    fs::write(path, render_html_report(report)).map_err(|e| format!("{}: {e}", path.display()))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn gamut_math_and_report_parsing() {
        let ratio = gamut_coverage_ratio(&SRGB_PRIMARIES, &SRGB_PRIMARIES);
        assert!((ratio - 1.0).abs() < 1e-6);

        let sample_json = r#"[{
            "model": "PA32UCXR",
            "ssn_color_calibration": "S123456",
            "color_meter_model": "CA-410",
            "start_time": "20260115103000",
            "sdr_gamma": "2.21",
            "srgb_calibrated_gamma": "2.20",
            "srgb_cct": "6480,6502,6505",
            "srgb_delta_e": "0.42,0.85,1.10",
            "srgb_color_11_x": 0.4124, "srgb_color_11_y": 0.2126, "srgb_color_11_z": 0.0193,
            "srgb_color_15_x": 0.3576, "srgb_color_15_y": 0.7152, "srgb_color_15_z": 0.1192,
            "srgb_color_19_x": 0.1805, "srgb_color_19_y": 0.0722, "srgb_color_19_z": 0.9505
        }]"#;
        let report = parse_report_json(sample_json).unwrap();
        assert_eq!(report.model, "PA32UCXR");
        assert!(report.gamut_pass && report.cct_pass && report.gamma_pass);
        assert!(report.delta_e_avg > 0.7 && report.delta_e_max > 1.0);
        let html = render_html_report(&report);
        assert!(html.contains("<svg") && html.contains("PA32UCXR"));
    }
}
