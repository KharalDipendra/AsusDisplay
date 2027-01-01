//! Layer 0: OS-independent protocol definitions, parsers, wire framing, and feature catalog.

pub mod caps;
pub mod catalog;
pub mod ddc_wire;
pub mod edid;
pub mod registry;

pub type Result<T> = std::result::Result<T, String>;

/// Reply to a "Get VCP Feature" request.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Vcp {
    pub current: u16,
    pub max: u16,
}

/// Strict parser for decimal (optionally negative) and `0x`/`0X` unsigned hex integers.
pub fn parse_number(s: &str) -> Option<i64> {
    let s = s.trim();
    if s.is_empty() || s.starts_with('+') { return None; }
    if let Some(hex) = s.strip_prefix("0x").or_else(|| s.strip_prefix("0X")) {
        return (!hex.is_empty() && hex.bytes().all(|b| b.is_ascii_hexdigit()))
            .then(|| i64::from_str_radix(hex, 16).ok()).flatten();
    }
    let digits = s.strip_prefix('-').unwrap_or(s);
    (!digits.is_empty() && digits.bytes().all(|b| b.is_ascii_digit())).then(|| s.parse().ok()).flatten()
}

/// Parses common CLI boolean spellings (`on`/`1`/`true`/`yes` vs `off`/`0`/`false`/`no`).
pub fn parse_bool(s: &str) -> Option<bool> {
    let s = s.trim();
    if ["on", "1", "true", "yes"].iter().any(|&v| s.eq_ignore_ascii_case(v)) { Some(true) }
    else if ["off", "0", "false", "no"].iter().any(|&v| s.eq_ignore_ascii_case(v)) { Some(false) }
    else { None }
}

/// Clamps a DDC/CI sleep multiplier to a safe finite range so `Duration::from_secs_f64` never panics.
pub fn sanitize_sleep_multiplier(mult: f64) -> f64 {
    if mult.is_finite() && mult > 0.0 { mult.clamp(0.1, 20.0) } else { 1.0 }
}

/// Formats an ASUS scalar firmware number from VCP `0xFF` (`MCE###` for `<= 100`, `MCM###` for `> 100`).
pub fn format_fw_label(ver: u16) -> String {
    if ver <= 100 { format!("MCE{ver:03}") } else { format!("MCM{ver:03}") }
}
