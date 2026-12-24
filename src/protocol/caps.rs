//! MCCS capabilities string parser, firmware-versioned cache, ProArt nits mapping, and fallbacks.

use std::collections::BTreeMap;
use std::fs;
use std::path::PathBuf;
use serde::{Deserialize, Serialize};
use super::catalog::{ProductLine, bare_model};

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(untagged)]
pub enum CachedEntry { Plain(String), WithFw { raw: String, firmware: Option<u16> } }

fn cache_path() -> PathBuf { crate::platform::config_dir().join("caps_cache.json") }
pub fn cache_key(model: &str, serial: Option<&str>) -> Option<String> {
    let m = model.trim();
    (!m.is_empty() && !m.eq_ignore_ascii_case("unknown")).then(|| format!("{m}::{}", serial.map(str::trim).unwrap_or("")))
}
pub fn resolve_cached_entry(entry: &CachedEntry, current_fw: Option<u16>) -> Option<&str> {
    match entry {
        CachedEntry::Plain(s) => (!s.trim().is_empty()).then_some(s.as_str()),
        CachedEntry::WithFw { raw, firmware } => (!raw.trim().is_empty() && !matches!((*firmware, current_fw), (Some(c), Some(l)) if c != l)).then_some(raw.as_str()),
    }
}
pub fn load_cached_with_fw(key: &str, current_fw: Option<u16>) -> Option<String> {
    let map: BTreeMap<String, CachedEntry> = serde_json::from_str(&fs::read_to_string(cache_path()).ok()?).ok()?;
    resolve_cached_entry(map.get(key)?, current_fw).map(str::to_string)
}
pub fn save_cached_with_fw(key: &str, raw: &str, firmware: Option<u16>) {
    if raw.trim().is_empty() { return; }
    let path = cache_path();
    let mut map: BTreeMap<String, CachedEntry> = fs::read_to_string(&path).ok().and_then(|t| serde_json::from_str(&t).ok()).unwrap_or_default();
    if matches!(map.get(key), Some(CachedEntry::WithFw { raw: e, firmware: ef }) if e == raw && *ef == firmware) { return; }
    map.insert(key.to_string(), CachedEntry::WithFw { raw: raw.to_string(), firmware });
    let _ = crate::platform::write_json(&path, &map);
}
pub fn clear_cache() { let _ = fs::remove_file(cache_path()); }

const HEX_LUT: [u8; 256] = {
    let mut t = [0xFFu8; 256];
    let mut i = 0u8;
    while i < 10 { t[(b'0' + i) as usize] = i; i += 1; }
    let mut i = 0u8;
    while i < 6 { t[(b'a' + i) as usize] = 10 + i; t[(b'A' + i) as usize] = 10 + i; i += 1; }
    t
};

#[inline]
fn parse_hex(tok: &[u8], max_len: usize) -> Option<u16> {
    if tok.is_empty() || tok.len() > max_len { return None; }
    let mut val = 0u16;
    for &b in tok { let d = HEX_LUT[b as usize]; if d == 0xFF { return None; } val = (val << 4) | u16::from(d); }
    Some(val)
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Capabilities { pub raw: String, pool: Vec<u16>, present: [u64; 4], ranges: [(u32, u16); 256] }

impl Capabilities {
    pub fn parse(raw: &str) -> Capabilities {
        let sec = vcp_section(raw.as_bytes());
        let (mut pool, mut present, mut ranges, mut i, n) = (Vec::with_capacity(64), [0u64; 4], [(0u32, 0u16); 256], 0, sec.len());
        while i < n {
            while i < n && (sec[i].is_ascii_whitespace() || sec[i] == b')') { i += 1; }
            if i >= n { break; }
            if sec[i] == b'(' { i += 1; continue; }
            let start = i;
            while i < n && !sec[i].is_ascii_whitespace() && !matches!(sec[i], b'(' | b')') { i += 1; }
            let Some(code) = parse_hex(&sec[start..i], 2).map(|v| v as u8) else {
                while i < n && sec[i].is_ascii_whitespace() { i += 1; }
                if i < n && sec[i] == b'(' { i += 1; while i < n && sec[i] != b')' { i += 1; } if i < n { i += 1; } }
                continue;
            };
            let val_start = pool.len();
            while i < n && sec[i].is_ascii_whitespace() { i += 1; }
            if i < n && sec[i] == b'(' {
                i += 1;
                while i < n {
                    while i < n && sec[i].is_ascii_whitespace() { i += 1; }
                    if i >= n || sec[i] == b')' { if i < n { i += 1; } break; }
                    let vs = i;
                    while i < n && !sec[i].is_ascii_whitespace() && !matches!(sec[i], b'(' | b')') { i += 1; }
                    if let Some(v) = parse_hex(&sec[vs..i], 4) { pool.push(v); }
                    if i < n && sec[i] == b'(' { i += 1; }
                }
            }
            let idx = usize::from(code);
            present[idx >> 6] |= 1u64 << (idx & 63);
            ranges[idx] = (val_start as u32, (pool.len() - val_start).min(u16::MAX as usize) as u16);
        }
        Capabilities { raw: raw.to_string(), pool, present, ranges }
    }

    #[inline] pub fn has(&self, code: u8) -> bool { let i = usize::from(code); (self.present[i >> 6] & (1u64 << (i & 63))) != 0 }
    #[inline] pub fn values(&self, code: u8) -> Option<&[u16]> {
        self.has(code).then(|| { let (s, l) = self.ranges[usize::from(code)]; &self.pool[s as usize..s as usize + usize::from(l)] })
    }
    #[inline] pub fn len(&self) -> usize { self.present.iter().map(|w| w.count_ones() as usize).sum() }
    #[inline] pub fn is_empty(&self) -> bool { self.present == [0; 4] }
    pub fn codes(&self) -> impl Iterator<Item = u8> + '_ {
        self.present.iter().enumerate().flat_map(|(wi, &word)| {
            let (mut w, base) = (word, (wi * 64) as u8);
            std::iter::from_fn(move || (w != 0).then(|| { let tz = w.trailing_zeros() as u8; w &= w - 1; base + tz }))
        })
    }
    pub fn vcp_map(&self) -> BTreeMap<u8, Vec<u16>> { self.codes().map(|c| (c, self.values(c).unwrap_or_default().to_vec())).collect() }
    pub fn brightness_nits_params(&self) -> Option<(u16, u16)> { match self.values(0x10)? { &[min, div] => Some((min, div)), _ => None } }
}

pub fn step_to_nits(step: u16, max_step: u16, min_nits: u16, div_nits: u16) -> String {
    let (min_n, div_n, step, max_s) = (u64::from(min_nits), u64::from(div_nits).max(u64::from(min_nits)), u64::from(step), u64::from(max_step));
    let div_step = (div_n - min_n) + 1;
    if max_s > 0 && step >= max_s { "Max".into() }
    else if step <= 1 { format!("{min_n} nits") }
    else if step <= div_step { format!("{} nits", min_n + (step - 1)) }
    else { format!("{} nits", div_n + (step - div_step) * 10) }
}

fn vcp_section(raw: &[u8]) -> &[u8] {
    let Some(pos) = raw.windows(4).position(|w| w.eq_ignore_ascii_case(b"vcp(")) else { return &[] };
    let (start, mut depth) = (pos + 4, 1i32);
    for (i, &b) in raw[start..].iter().enumerate() {
        if b == b'(' { depth += 1; } else if b == b')' { depth -= 1; if depth == 0 { return &raw[start..start + i]; } }
    }
    &raw[start..]
}

pub fn fallback(model: &str) -> Option<&'static str> {
    let model = bare_model(model);
    if let Some((_, caps)) = FALLBACKS.iter().find(|(n, _)| model.eq_ignore_ascii_case(n)) { return Some(caps); }
    (ProductLine::from_model(model) == ProductLine::ProArt).then(|| if model.bytes().any(|b| b == b'v' || b == b'V') { PROART } else { PROART_WITHOUT_V })
}

const FALLBACKS: [(&str, &str); 4] = [
    ("pg49wcd", "(prot(monitor)type(LCD)model(PG49WCD)cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 52 60(0F 11 1A) 62 72(50 78 96) 86(02 0B) 8A 8D(01 02) AC AE B2 B6 C6 C8 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 30 31) D6(01 05) DC(03 0B 0D 0E 11 12 13 14 20) DF E2(00 01 02 03 04 05) e3(07 08 09 0a 0b 0c) E4(00 01) E6(00 01) E8(01 02 03 04 05 06 07 08) E9(00 01) EA(00 01) EB(00 01) EC(00 06 07 08 09 0A 0B) EE(00 1E 28 32 3C 5A) EF(00 01 02 03 FF) F0(00 01 02 03 04) F2(01 02) F6(00 01 02) FC(87FF) FD(00FD) FF)mswhql(1)asset_eep(40)mccs_ver(2.5))"),
    ("pg34wcdm", "(prot(monitor)type(LCD)model(PG34WCDM)cmds(01 02 03 07 0C E3 F3)vcp(02 03 04 08 10 12 14(05 06 08 0B) 16 18 1A 52 60(0F 11 12 1A) 62 72(50 60 78 90 A0) 86(02 0B) 87 8D(01 02) CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 26 27) D6(01 05) DC(01 02 04 05 06 07 08 09 0A) DF E0(00 01 02 03 04 05) E1(00 01) E2(01 02 03) E3(00 01 02 03 04 05 06 07 08 09 0A 0B 0C) E4(00 01 02 03 04 05) E5(00 01 02 03) E6(00 01 02 03 04) E7(00 01) E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(00 01) EF F0(00 01) F2 F3(02 03) F4 F5 F6 F7 F8(00 02 04 08) F9(00 01 02 03) FA FB FC(849F) FD(00FD) FF) mswhql(1)mccs_ver(2.0)asset_eep(32)mpu_ver(01))"),
    ("pg32ucdm", "(prot(monitor)type(LCD)model(PG32UCDM)cmds(01 02 03 07 0C E3 F3)vcp(04 08 0B 0C 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 60(11 12 0F 1A) 72 87 8A CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) DC(01 02 04 05 06 07 08 09 0A) E1(00 01) E2(01 02 03) E3(07 08 09 0a 0b 0c) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6 E7(00 01) E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(00 01) EE EF F2 F3(01 02 03) F4(00 01 02 03 04 05) F5 F6 F7 F8(00 02 04 08) F9(00 01 02 03) FA FB FC(87FF) FD(00FD) FF)mswhql(1)asset_eep(40)mccs_ver(2.5))"),
    ("xg27acdng", "(prot(monitor)type(LCD)model(XG27ACDNG)cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 52 60(0F 11 12 1A) 62 72(50 64 78 8C A0) 86(02 0B) 8A 8D(01 02) AC AE B2 B6 C6 C8 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) DC(01 02 04 05 06 07 08 09 0A) DF E1(00 01) E2(00 01 02 03) E3(00 07 08 09 0a 0b 0c) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6(00 01 02 03 04) E7(00 01) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(01 FF) EE(00 01) EF(02 0A) F3(02 03 04) F4(00 01 02 03 04) F5 F6 F7 F8(00 02 04 08) F9 FA FB FC(019F) FD(7879) FF)mswhql(1)asset_eep(40)mccs_ver(2.5))"),
];
const PROART: &str = "(prot(monitor) type(LCD)model(ProArtDisplay) cmds(01 02 03 07 0C F3) vcp(02 04 05 08 0B 0C 0F 10 12 14(04 05 08 0E 0F 11) 16 18 1A 52 60(0F 11 15) 61(01 02 03) 62 6B(00 01) 6C 6E 70 72 82(00 01) 87 8A 90 AA(01 02 03 04) C0 C6 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 02 04 05) DD(00 01) E0 E1(00 01) E3(01 05 08 09 0A 0B 0E 14 16 17 1F 20) E4(00 01 02 03) E5(0503) E6 E7(00 02 06 60 61 62 63 70 71 72) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07 08 09 0A 0B) EC(01 FF) EF F2 F4(00 01 02 03 04 05 09 0A FE) F5 F6 F7 F8 FB(01 02 03 04 08 09 0A 0B 0C 0E) FC(183D) FD(1A04) FF)mccs_ver(2.2)asset_eep(32)mpu(01)mswhql(1))";
const PROART_WITHOUT_V: &str = "(prot(monitor) type(LCD)model(ProArtDisplay) cmds(01 02 03 07 0C F3) vcp(02 04 05 08 0B 0C 10 12 14(04 05 08 0E 0F) 16 18 1A 52 60(11 12 0F) 62 6C 6E 70 72 86(01 02 0B) 87(00 0A 14 1E 28 32 3C 46 50 5A 64) 8A 8D(01 02) 90 AC AE B6 C6 C8 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) DF DC(26 0D 27 28 25 24 21 20 0E 0F) E1(00 01) E3(01 05 08 09 0A 0B 0E 0F 10 11 12 16 17 1E) E4(00 01 02 03 04) E6 E7(00 01 02 60 61 62 63 70 71 72) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(00 FF) ED(00 01 02 03) EF F2 F3(01 02 03) F4(00 01 02 03 04 05) F5 F7 F8 F9 FB(01 02 03 04 06 07 08 09 0A 0B 0C 0E 0F) FC(081F) FD(1A05) FF)mccs_ver(2.2)asset_eep(32)mpu(01)mswhql(1))";

#[cfg(test)]
pub const XG27ACDMS: &str = "(prot(monitor)type(LCD)model(XG27ACDMS)cmds(01 02 03 07 0C E3 F3)vcp(04 08 0B 0C 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 5F(0005) 60(11 0F 1A) 61(01 02) 72 87 8A C0 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) DC(0000 0100 0200 01 02 04 05 06 07 08 09 0A) DD(00 01) E1(00 01) E2(0000 0100 00 01 02 03 04) E3(00 07 08 09 0a 0b 0c 0d 0e 0f) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6 E7(00 01) E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(00 01) EE EF F2 F3(FE) F4(00 01 02 03 04 05) F5 F6 F7 F8(00 02 04 08) F9 FA FB FC(0C1F) FD(7879) FF)mswhql(1)asset_eep(40)mccs_ver(2.5))";
