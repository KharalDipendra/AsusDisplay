//! Markdown diagnostic report generator for a monitor (reuses VCP cache across vendor scan).

use std::collections::HashMap;
use std::fmt::Write;

use crate::device::monitor::{BLOCKED_BATCH_CODES, Monitor};
use crate::protocol::catalog::Kind;

/// Advertised VCP codes skipped by the read-only unmapped scan in support reports:
/// MCCS write-only/reset/action/table/FIFO codes (`0x00`–`0x06`, `0x08`, `0x0A`–`0x0C`, `0x1E`, `0x1F`,
/// `0x52`, `0x74`–`0x76`, `0xB0`, `0xC2`, `0xC4`, `0xC7`, `0xCF`) plus `BLOCKED_BATCH_CODES` (`0xD6`, `0xE2`, `0xE8`, `0xEB`, `0xEC`).
pub fn is_report_scan_skipped(code: u8) -> bool {
    BLOCKED_BATCH_CODES.contains(&code)
        || matches!(
            code,
            0x00 | 0x01 | 0x02 | 0x03 | 0x0B | 0x0C | 0x1E | 0x1F | 0x52 | 0x74 | 0x75 | 0x76 | 0xB0 | 0xC2 | 0xC4 | 0xC7 | 0xCF
        )
}

pub fn generate_device_report(mon: &mut Monitor) -> String {
    let (mut out, mut cache) = (String::with_capacity(4096), HashMap::new());
    let (model, connector, id) = (mon.model.clone(), mon.connector.clone().unwrap_or_else(|| "-".into()), mon.id.clone());
    let panel = format!("{:?}{}", mon.product_line(), if mon.is_oled() { " (OLED)" } else { "" });
    let old_layout = mon.old_layout();
    let (is_asus, is_asus_vcp, table_kind) = (mon.is_asus(), mon.is_asus_vcp(), if old_layout { "old DisplayWidget" } else if mon.new_table() { "new (v2)" } else { "legacy" });

    let ff = mon.get_vcp(0xFF);
    let fw = match &ff {
        Ok(v) => format!("{} (panel 0x{:02X})", v.max, v.current & 0xFF),
        Err(_) => {
            let fa = mon.get_vcp(0xFA);
            let s = match &fa { Ok(v) => format!("0xFA={} (max {})", v.current, v.max), Err(_) => "unavailable".into() };
            cache.insert(0xFA, fa);
            s
        }
    };
    cache.insert(0xFF, ff);

    let (caps_count, caps_raw) = match mon.capabilities() {
        Ok(c) => (c.len().to_string(), Ok(c.raw.clone())),
        Err(e) => ("unavailable".into(), Err(e)),
    };

    let pm = mon.profile_match();
    let profile_info = match pm.category() {
        Some(cat) => format!("{:?} ({:?})", pm.trust, cat),
        None => format!("{:?}", pm.trust),
    };
    let _ = writeln!(out, "## Monitor Identity\n\n| Field | Value |\n|---|---|");
    let _ = writeln!(out, "| Model | {} |\n| Connector | {} |\n| Bus / ID | `{}` |", md_escape(&model), md_escape(&connector), md_escape(&id));
    let _ = writeln!(out, "| Panel Type | {} |\n| Registry Profile | {} |\n| ASUS Detected | {is_asus} (0xEF vendor: {is_asus_vcp}) |", md_escape(&panel), md_escape(&profile_info));
    let _ = writeln!(out, "| VCP Table | {table_kind} |\n| Firmware | {} |\n| Capabilities VCP Count | {caps_count} |", md_escape(&fw));

    let raw_body = caps_raw.unwrap_or_else(|e| format!("<unavailable: {e}>"));
    let fence = code_fence(&raw_body);
    let _ = writeln!(out, "\n## Raw Capabilities\n\n{fence}text\n{raw_body}\n{fence}");
    let _ = writeln!(out, "\n## Supported Features\n\n| Code | Feature | CLI Name | Value | Max | Raw (SH/SL) |\n|---|---|---|---|---|---|");

    let supported = mon.features(false);
    let mut covered = [false; 256];
    for c in 0xE0u8..=0xFF { covered[usize::from(c)] = true; }
    for f in &supported {
        covered[usize::from(f.code)] = true;
        if f.kind == Kind::Action { continue; }
        match mon.read_cached(f, &mut cache) {
            Ok(r) => { let _ = writeln!(out, "| `0x{:02X}` | {} | `{}` | {} | {} | `0x{:04X}` (`0x{:02X}` / `0x{:02X}`) |",
                f.code, md_escape(f.label), f.key, md_escape(&r.text), r.max, r.current, r.current >> 8, r.current & 0xFF); }
            Err(e) => { let _ = writeln!(out, "| `0x{:02X}` | {} | `{}` | <{}> | - | - |",
                f.code, md_escape(f.label), f.key, md_escape(&e)); }
        }
    }

    let _ = writeln!(out, "\n## Vendor VCP Scan (`0xE0`–`0xFE`)\n\n| Code | Current | Max | Raw (SH/SL) |\n|---|---|---|---|");
    let mut found = false;
    for code in 0xE0u8..=0xFE {
        // Skip ASUS write-only command codes (GamePlus move, OSD keys, mode reset) on current layouts.
        if !old_layout && matches!(code, 0xE8 | 0xEB | 0xEC) && !cache.contains_key(&code) { continue; }
        if let Ok(v) = cache.entry(code).or_insert_with(|| mon.get_vcp(code)).clone() {
            found = true;
            let _ = writeln!(out, "| `0x{code:02X}` | {} (`0x{:04X}`) | {} (`0x{:04X}`) | `0x{:02X}` / `0x{:02X}` |",
                v.current, v.current, v.max, v.max, v.current >> 8, v.current & 0xFF);
        }
    }
    if !found { let _ = writeln!(out, "| - | No responding vendor VCP codes | - | - |"); }

    let unmapped: Vec<u8> = mon.capabilities().ok()
        .map(|c| c.codes().filter(|&code| !covered[usize::from(code)] && !is_report_scan_skipped(code)).collect())
        .unwrap_or_default();
    if !unmapped.is_empty() {
        let _ = writeln!(out, "\n## Unmapped Advertised VCP Scan\n\n| Code | Current | Max | Raw (SH/SL) |\n|---|---|---|---|");
        let mut found_unmapped = false;
        for code in unmapped {
            if let Ok(v) = cache.entry(code).or_insert_with(|| mon.get_vcp(code)).clone() {
                found_unmapped = true;
                let _ = writeln!(out, "| `0x{code:02X}` | {} (`0x{:04X}`) | {} (`0x{:04X}`) | `0x{:02X}` / `0x{:02X}` |",
                    v.current, v.current, v.max, v.max, v.current >> 8, v.current & 0xFF);
            }
        }
        if !found_unmapped { let _ = writeln!(out, "| - | No responding unmapped advertised VCP codes | - | - |"); }
    }
    out
}

fn md_escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for ch in s.chars() {
        match ch { '|' => out.push_str("\\|"), '`' => out.push_str("\\`"), '\r' => {} '\n' => out.push(' '), _ => out.push(ch) }
    }
    out
}

fn code_fence(body: &str) -> &'static str {
    if body.contains("````") { "`````" } else if body.contains("```") { "````" } else { "```" }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn escapes_md_and_picks_fence() {
        assert_eq!(md_escape("a|b`c\r\nd"), r"a\|b\`c d");
        assert_eq!((code_fence("ok"), code_fence("```"), code_fence("````")), ("```", "````", "`````"));
    }
}
