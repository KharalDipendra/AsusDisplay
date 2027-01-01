//! Public ASUS CDN monitor firmware update checker (`DisplayFWUpdateManager.cs`).

use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicUsize, Ordering};

use serde::{Deserialize, Serialize};

use crate::device::monitor::Monitor;
use crate::protocol::catalog::ProductLine;
use crate::protocol::registry::FirmwareScope;
pub use crate::protocol::format_fw_label;
use crate::protocol::Result;
use crate::transport::http;

const CDN_BASE: &str = "https://dlcdnets.asus.com/pub/ASUS/LCD%20Monitors";
const MAX_PROBE_WORKERS: usize = 6;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct FirmwareCheckResult {
    pub model: String, pub current_fw: Option<u16>, pub current_fw_label: Option<String>, pub current_mcu: Option<u16>,
    pub latest_fw: Option<u16>, pub latest_mcu: Option<u16>, pub download_url: Option<String>, pub up_to_date: bool,
}

pub fn normalize_scalar_version(ver: u16) -> u16 { if ver < 100 { ver + 100 } else { ver } }

fn percent_encode(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for b in s.bytes() {
        if b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_' | b'.' | b'~') { out.push(b as char); } else { let _ = write!(out, "%{b:02X}"); }
    }
    out
}

pub fn firmware_url(model: &str, scalar: u16, mcu: Option<u16>) -> String {
    let enc = percent_encode(model.trim());
    match mcu { Some(m) => format!("{CDN_BASE}/{enc}/ASUS_{enc}_MCM{scalar}.{m}.zip"), None => format!("{CDN_BASE}/{enc}/ASUS_{enc}_MCM{scalar}.zip") }
}

pub fn candidate_urls(model: &str, line: ProductLine, scalar: u16, mcu: Option<u16>) -> Vec<(u16, Option<u16>, String)> {
    let (base, mut out) = (normalize_scalar_version(scalar), Vec::new());
    let mut push = |s: u16, m: Option<u16>| out.push((s, m, firmware_url(model, s, m)));
    if let Some(m) = mcu.filter(|&v| line == ProductLine::ProArt && v > 0) {
        for i in (1..=10u16).rev() {
            let Some(ns) = base.checked_add(i) else { continue };
            for j in (0..=20u16).rev() { if let Some(nm) = m.checked_add(j) { push(ns, Some(nm)); } }
            push(ns, None);
        }
        for j in (1..=20u16).rev() { if let Some(nm) = m.checked_add(j) { push(base, Some(nm)); } }
    } else {
        for i in (1..=10u16).rev() { if let Some(ns) = base.checked_add(i) { push(ns, None); } }
    }
    out
}

fn probe_newest(candidates: &[(u16, Option<u16>, String)]) -> Option<usize> {
    if candidates.is_empty() { return None; }
    let (next, best) = (AtomicUsize::new(0), AtomicUsize::new(usize::MAX));
    std::thread::scope(|s| for _ in 0..candidates.len().min(MAX_PROBE_WORKERS) {
        s.spawn(|| loop {
            let idx = next.fetch_add(1, Ordering::Relaxed);
            if idx >= candidates.len() || idx >= best.load(Ordering::Acquire) { break; }
            if http::head_ok(&candidates[idx].2, 3) { best.fetch_min(idx, Ordering::AcqRel); break; }
        });
    });
    let found = best.load(Ordering::Acquire);
    (found < candidates.len()).then_some(found)
}

pub fn check_monitor(mon: &mut Monitor) -> Result<FirmwareCheckResult> {
    if mon.profile_match().firmware_scope() == FirmwareScope::OutOfScope { return Err(format!("{} isn't an ASUS monitor, so there is no firmware to check", mon.model)); }
    let scalar = mon.firmware_raw().ok_or_else(|| format!("couldn't read firmware version from {}", mon.model))?;
    let mcu = mon.is_self_calibration().then(|| mon.mcu_firmware_raw()).flatten();
    let candidates = candidate_urls(&mon.model, mon.product_line(), scalar, mcu);
    let found = probe_newest(&candidates).map(|i| candidates[i].clone());
    Ok(FirmwareCheckResult {
        model: mon.model.clone(), current_fw: Some(scalar), current_fw_label: Some(format_fw_label(scalar)), current_mcu: mcu,
        latest_fw: found.as_ref().map(|x| x.0), latest_mcu: found.as_ref().and_then(|x| x.1), up_to_date: found.is_none(), download_url: found.map(|x| x.2),
    })
}

pub fn sanitize_download_filename(url: &str) -> Result<String> {
    let name = url.split(['#', '?']).next().unwrap_or("").rsplit('/').next().unwrap_or("");
    let lo = name.to_ascii_lowercase();
    if name.is_empty() || matches!(name, "." | "..") || name.contains("..") || name.contains(['\\', '/'])
        || ["%2f", "%5c", "%2e%2e"].iter().any(|p| lo.contains(p))
        || name.bytes().any(|b| b < 0x20 || b == 0x7F || matches!(b, b':' | b'*' | b'?' | b'"' | b'<' | b'>' | b'|'))
    { return Err(format!("unsafe firmware filename in URL: {url}")); }
    Ok(name.to_string())
}

pub fn download_update(url: &str, dest_dir: &Path) -> Result<PathBuf> {
    let dest = dest_dir.join(sanitize_download_filename(url)?);
    http::download_file(url, &dest, 60)?;
    Ok(dest)
}
