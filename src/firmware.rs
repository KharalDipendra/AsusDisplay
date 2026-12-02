//! Public ASUS CDN monitor firmware update checker (`DisplayFWUpdateManager.cs`).
//! Probing is unauthenticated HTTP HEAD against ASUS's public CDN. Does not flash firmware directly.

use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};

use crate::{Monitor, ProductLine, Result, http};

const CDN_BASE: &str = "https://dlcdnets.asus.com/pub/ASUS/LCD%20Monitors";

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct FirmwareCheckResult {
    pub model: String,
    pub current_fw: Option<u16>,
    pub current_fw_label: Option<String>,
    pub current_mcu: Option<u16>,
    pub latest_fw: Option<u16>,
    pub latest_mcu: Option<u16>,
    pub download_url: Option<String>,
    pub up_to_date: bool,
}

/// DWC `DisplayFWUpdateManager.ReplaceFirstDigit`: normalizes scalar FW integers (`<=100` -> `100 + v%100`).
pub fn normalize_scalar_version(ver: u16) -> u16 {
    (ver % 100) + 100
}

pub fn format_fw_label(ver: u16) -> String {
    if ver <= 100 { format!("MCE{ver}") } else { format!("MCM{ver}") }
}

pub fn firmware_url(model: &str, scalar: u16, mcu: Option<u16>) -> String {
    let model = model.trim();
    match mcu {
        Some(m) => format!("{CDN_BASE}/{model}/ASUS_{model}_MCM{scalar}.{m}.zip"),
        None => format!("{CDN_BASE}/{model}/ASUS_{model}_MCM{scalar}.zip"),
    }
}

/// Generates candidate `(scalar, mcu, url)` probes in newest-first order matching DWC.
pub fn candidate_urls(model: &str, line: ProductLine, scalar: u16, mcu: Option<u16>) -> Vec<(u16, Option<u16>, String)> {
    let mut out = Vec::new();
    let has_mcu = line == ProductLine::ProArt && mcu.is_some_and(|v| v > 0);
    for i in (1..=10u16).rev() {
        let next_scalar = normalize_scalar_version(scalar.saturating_add(i));
        if let Some(m) = mcu.filter(|_| has_mcu) {
            for j in (1..=20u16).rev() {
                let next_mcu = m.saturating_add(j);
                out.push((next_scalar, Some(next_mcu), firmware_url(model, next_scalar, Some(next_mcu))));
            }
        } else {
            out.push((next_scalar, None, firmware_url(model, next_scalar, None)));
        }
    }
    out
}

pub fn check_monitor(mon: &mut Monitor) -> Result<FirmwareCheckResult> {
    let scalar = mon
        .firmware_raw()
        .ok_or_else(|| format!("couldn't read firmware version from {}", mon.model))?;
    let mcu = if mon.is_self_calibration() {
        mon.mcu_firmware_raw()
    } else {
        None
    };
    let line = mon.product_line();
    let candidates = candidate_urls(&mon.model, line, scalar, mcu);

    let mut found = None;
    for (cand_scalar, cand_mcu, url) in candidates {
        if http::head_ok(&url, 3) {
            found = Some((cand_scalar, cand_mcu, url));
            break;
        }
    }

    Ok(FirmwareCheckResult {
        model: mon.model.clone(),
        current_fw: Some(scalar),
        current_fw_label: Some(format_fw_label(scalar)),
        current_mcu: mcu,
        latest_fw: found.as_ref().map(|x| x.0),
        latest_mcu: found.as_ref().and_then(|x| x.1),
        up_to_date: found.is_none(),
        download_url: found.map(|x| x.2),
    })
}

pub fn download_update(url: &str, dest_dir: &Path) -> Result<PathBuf> {
    let filename = url.rsplit('/').next().filter(|s| !s.is_empty()).unwrap_or("firmware.zip");
    let dest = dest_dir.join(filename);
    http::download_file(url, &dest, 60)?;
    Ok(dest)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn formats_and_builds_cdn_urls() {
        assert_eq!(format_fw_label(98), "MCE98");
        assert_eq!(format_fw_label(102), "MCM102");
        assert_eq!(normalize_scalar_version(102), 102);
        assert_eq!(normalize_scalar_version(205), 105);

        assert_eq!(
            firmware_url("XG27ACDMS", 105, None),
            "https://dlcdnets.asus.com/pub/ASUS/LCD%20Monitors/XG27ACDMS/ASUS_XG27ACDMS_MCM105.zip"
        );
        assert_eq!(
            firmware_url("PA32UCXR", 108, Some(12)),
            "https://dlcdnets.asus.com/pub/ASUS/LCD%20Monitors/PA32UCXR/ASUS_PA32UCXR_MCM108.12.zip"
        );

        let cands = candidate_urls("XG27ACDMS", ProductLine::Gaming, 102, None);
        assert_eq!(cands.len(), 10);
        assert_eq!(cands[0].0, 112);
        assert_eq!(cands[9].0, 103);
    }
}
