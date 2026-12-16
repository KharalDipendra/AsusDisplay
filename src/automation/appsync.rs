//! AppSync automatic per-application picture-mode / profile switching.

use std::{collections::HashSet, fs};
use serde::{Deserialize, Serialize};
use crate::{platform::{load_json, save_json}, protocol::Result};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct AppRule {
    pub id: String, pub name: String, pub process_match: String, pub target_mode: Option<u16>,
    pub target_profile: Option<String>, #[serde(default)] pub monitor: Option<String>, pub enabled: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct AppSyncConfig {
    pub enabled: bool, pub poll_interval_ms: u64, pub default_mode: Option<u16>,
    #[serde(default)] pub target_monitor: Option<String>, #[serde(default)] pub only_when_on_monitor: bool, pub rules: Vec<AppRule>,
}

impl Default for AppSyncConfig {
    fn default() -> Self { Self { enabled: false, poll_interval_ms: 2000, default_mode: None, target_monitor: None, only_when_on_monitor: false, rules: Vec::new() } }
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct InstalledApp { pub name: String, pub process_match: String }

pub fn load_appsync_config() -> AppSyncConfig { load_json("appsync.json") }
pub fn save_appsync_config(cfg: &AppSyncConfig) -> Result<()> { save_json("appsync.json", cfg) }

pub fn exe_basename(arg: &str) -> Option<String> {
    let t = arg.trim();
    let name = t.rsplit(['/', '\\']).next().unwrap_or(t).trim();
    (!name.is_empty()).then(|| name.to_ascii_lowercase())
}

const CHAR_MASK: [u64; 256] = {
    let (mut t, mut i) = ([0u64; 256], 0usize);
    while i < 256 {
        t[i] = match i as u8 {
            b'a'..=b'z' => 1u64 << (i - b'a' as usize), b'A'..=b'Z' => 1u64 << (i - b'A' as usize),
            b'0'..=b'9' => 1u64 << (26 + i - b'0' as usize), b'_' => 1u64 << 36, b'-' => 1u64 << 37, b'.' => 1u64 << 38, _ => 0,
        };
        i += 1;
    }
    t
};

#[inline] fn char_mask(b: &[u8]) -> u64 { b.iter().fold(0u64, |m, &c| m | CHAR_MASK[c as usize]) }
#[inline] fn ascii_trim_stem(s: &str) -> (&[u8], &[u8]) { let t = s.trim().as_bytes(); (t, if t.len() >= 4 && t[t.len() - 4..].eq_ignore_ascii_case(b".exe") { &t[..t.len() - 4] } else { t }) }
#[inline] fn contains_ascii_icase(h: &[u8], n: &[u8]) -> bool {
    if n.is_empty() || n.len() > h.len() { return false; }
    let (lo, hi) = (n[0].to_ascii_lowercase(), n[0].to_ascii_uppercase());
    (0..=h.len() - n.len()).any(|i| (h[i] == lo || h[i] == hi) && h[i..i + n.len()].eq_ignore_ascii_case(n))
}
#[inline] fn matches_pair(n: &[u8], ns: &[u8], p: &[u8], ps: &[u8]) -> bool { ps.eq_ignore_ascii_case(ns) || contains_ascii_icase(p, n) }

/// Zero-allocation bloom-accelerated rule match against the running process list.
pub fn match_active_rule<'a>(config: &'a AppSyncConfig, processes: &[String]) -> Option<&'a AppRule> {
    if processes.is_empty() { return None; }
    let mut it = config.rules.iter().filter(|r| r.enabled);
    loop {
        let (mut masks, mut slots, mut n) = ([0u64; 64], [None::<(&'a AppRule, &'a [u8], &'a [u8])>; 64], 0usize);
        for rule in it.by_ref() {
            let (needle, stem) = ascii_trim_stem(&rule.process_match);
            if !stem.is_empty() { masks[n] = char_mask(stem); slots[n] = Some((rule, needle, stem)); n += 1; if n == 64 { break; } }
        }
        if n == 0 { return None; }
        let mut best = n;
        for proc in processes {
            let (pm, mut trimmed) = (char_mask(proc.as_bytes()), None::<(&[u8], &[u8])>);
            for (i, &rm) in masks[..best].iter().enumerate() {
                if (pm & rm) == rm {
                    let (pb, ps) = *trimmed.get_or_insert_with(|| ascii_trim_stem(proc));
                    if !ps.is_empty() && let Some((_, needle, stem)) = slots[i] && matches_pair(needle, stem, pb, ps) { best = i; break; }
                }
            }
            if best == 0 { break; }
        }
        if best < n { return slots[best].map(|(r, _, _)| r); }
    }
}

pub fn match_active_rule_with_foreground<'a>(config: &'a AppSyncConfig, foreground: Option<&str>, processes: &[String]) -> Option<&'a AppRule> {
    if let Some((pb, ps)) = foreground.map(ascii_trim_stem).filter(|(_, ps)| !ps.is_empty()) {
        let pm = char_mask(pb);
        if let Some(r) = config.rules.iter().filter(|r| r.enabled).find(|r| {
            let (n, ns) = ascii_trim_stem(&r.process_match);
            let rm = char_mask(ns);
            !ns.is_empty() && (pm & rm) == rm && matches_pair(n, ns, pb, ps)
        }) { return Some(r); }
    }
    match_active_rule(config, processes)
}

pub fn running_apps() -> (Option<String>, Vec<String>) { let (fg, _, p) = running_apps_with_monitor(); (fg, p) }

#[cfg(target_os = "linux")]
pub fn running_apps_with_monitor() -> (Option<String>, Option<String>, Vec<String>) {
    use crate::platform::unix::run_cmd;
    let fg = run_cmd("hyprctl", &["activewindow", "-j"]).and_then(|j| serde_json::from_str::<serde_json::Value>(&j).ok())
        .and_then(|v| v.get("class")?.as_str().filter(|s| !s.is_empty()).map(str::to_ascii_lowercase))
        .or_else(|| {
            let pid: u32 = run_cmd("xdotool", &["getwindowfocus", "getwindowpid"])?.trim().parse().ok()?;
            let s = fs::read_to_string(format!("/proc/{pid}/comm")).ok()?.trim().to_ascii_lowercase();
            (!s.is_empty()).then_some(s)
        });
    (fg, None, list_running_processes())
}

#[cfg(target_os = "linux")]
pub fn list_running_processes() -> Vec<String> {
    let (mut seen, mut out) = (HashSet::new(), Vec::new());
    let mut push = |n: String| if !n.is_empty() && seen.insert(n.clone()) { out.push(n); };
    for entry in fs::read_dir("/proc").into_iter().flatten().flatten() {
        if !entry.file_name().to_str().is_some_and(|s| !s.is_empty() && s.bytes().all(|b| b.is_ascii_digit())) { continue; }
        let path = entry.path();
        if let Ok(comm) = fs::read_to_string(path.join("comm")) { push(comm.trim().to_ascii_lowercase()); }
        if let Ok(exe) = fs::read_link(path.join("exe")) && let Some(b) = exe.file_name().and_then(|s| s.to_str()).and_then(exe_basename) { push(b); }
        if let Ok(cmd) = fs::read(path.join("cmdline")) && let Some(a0) = cmd.split(|&b| b == 0).next().and_then(|s| std::str::from_utf8(s).ok()) && let Some(b) = exe_basename(a0) { push(b); }
    }
    out
}

#[cfg(windows)]
pub fn running_apps_with_monitor() -> (Option<String>, Option<String>, Vec<String>) {
    use std::mem::{size_of, zeroed};
    use windows_sys::Win32::{Foundation::{CloseHandle, INVALID_HANDLE_VALUE}, Graphics::Gdi::{MONITOR_DEFAULTTONEAREST, MonitorFromWindow}, System::Diagnostics::ToolHelp::*, UI::WindowsAndMessaging::{GetForegroundWindow, GetWindowThreadProcessId}};
    use crate::platform::win;

    let (mut fg_pid, mut fg_mon) = (0u32, None);
    // SAFETY: Win32 foreground window & monitor queries with null checks.
    unsafe {
        let hwnd = GetForegroundWindow();
        if !hwnd.is_null() {
            GetWindowThreadProcessId(hwnd, &mut fg_pid);
            let hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            if !hm.is_null() && let Some(mi) = win::monitor_info(hm) { fg_mon = Some(win::from_wide(&mi.szDevice)).filter(|s| !s.is_empty()); }
        }
    }
    let snap = unsafe { CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) };
    if snap == INVALID_HANDLE_VALUE { return (None, fg_mon, Vec::new()); }
    let mut entry: PROCESSENTRY32W = unsafe { zeroed() };
    entry.dwSize = size_of::<PROCESSENTRY32W>() as u32;
    let (mut fg_exe, mut others) = (None, Vec::new());
    let mut ok = unsafe { Process32FirstW(snap, &mut entry) } != 0;
    while ok {
        let exe = win::from_wide(&entry.szExeFile).to_ascii_lowercase();
        if !exe.is_empty() { if fg_pid != 0 && entry.th32ProcessID == fg_pid { fg_exe = Some(exe); } else { others.push(exe); } }
        ok = unsafe { Process32NextW(snap, &mut entry) } != 0;
    }
    unsafe { CloseHandle(snap) };
    let (mut seen, mut out) = (HashSet::new(), Vec::new());
    for exe in fg_exe.clone().into_iter().chain(others) { if seen.insert(exe.clone()) { out.push(exe); } }
    (fg_exe, fg_mon, out)
}

#[cfg(windows)]
pub fn list_running_processes() -> Vec<String> { running_apps().1 }

pub fn discover_installed_apps() -> Vec<InstalledApp> {
    let (mut seen, mut apps) = (HashSet::new(), Vec::new());
    let mut push = |name: String, pm: String| {
        let k = pm.trim().to_ascii_lowercase();
        if !k.is_empty() && seen.insert(k.clone()) { apps.push(InstalledApp { name, process_match: k }); }
    };
    #[cfg(target_os = "linux")]
    {
        let mut dirs = vec![std::path::PathBuf::from("/usr/share/applications")];
        if let Some(h) = std::env::var_os("HOME").filter(|s| !s.is_empty()) { dirs.push(std::path::PathBuf::from(h).join(".local/share/applications")); }
        for p in dirs.into_iter().flat_map(|d| fs::read_dir(d).into_iter().flatten().flatten().map(|e| e.path())) {
            if p.extension().and_then(|s| s.to_str()) == Some("desktop") && let Ok(t) = fs::read_to_string(&p) && let Some(a) = parse_desktop_entry(&t) { push(a.name, a.process_match); }
        }
    }
    #[cfg(windows)]
    {
        let mut stack: Vec<_> = ["ProgramData", "APPDATA"].iter().filter_map(std::env::var_os).map(|r| (std::path::PathBuf::from(r).join(r"Microsoft\Windows\Start Menu\Programs"), 0u8)).collect();
        while let Some((dir, depth)) = stack.pop() {
            for e in fs::read_dir(&dir).into_iter().flatten().flatten() {
                let Ok(ft) = e.file_type() else { continue };
                let p = e.path();
                if ft.is_dir() { if depth < 8 { stack.push((p, depth + 1)); } }
                else if ft.is_file() && p.extension().and_then(|s| s.to_str()).is_some_and(|s| s.eq_ignore_ascii_case("lnk"))
                    && let Some(stem) = p.file_stem().and_then(|s| s.to_str()) { push(stem.into(), stem.to_ascii_lowercase()); }
            }
        }
    }
    for p in list_running_processes() { let s = p.strip_suffix(".exe").unwrap_or(&p); if s.len() >= 2 { push(s.into(), s.into()); } }
    apps.sort_by(|a, b| a.name.bytes().map(|c| c.to_ascii_lowercase()).cmp(b.name.bytes().map(|c| c.to_ascii_lowercase())).then_with(|| a.name.cmp(&b.name)));
    apps
}

fn first_exec_token(exec: &str) -> Option<String> {
    let mut chars = exec.chars().peekable();
    while chars.peek().is_some() {
        while chars.peek().is_some_and(|c| c.is_whitespace()) { chars.next(); }
        let (starts_q, mut tok, mut q) = (matches!(chars.peek(), Some('"' | '\'')), String::new(), None::<char>);
        while let Some(c) = chars.next() {
            match q {
                Some(k) if c == k => q = None,
                Some('"') | None if c == '\\' => if let Some(e) = chars.next() { tok.push(e); },
                Some(_) => tok.push(c),
                None if c.is_whitespace() => break,
                None if c == '"' || c == '\'' => q = Some(c),
                None => tok.push(c),
            }
        }
        if !tok.is_empty() && (starts_q || (tok != "env" && !tok.ends_with("/env") && !tok.contains('='))) { return Some(tok); }
    }
    None
}

pub fn parse_desktop_entry(text: &str) -> Option<InstalledApp> {
    let (mut name, mut exec, mut in_entry) = (None, None, false);
    for line in text.lines().map(str::trim) {
        if line.starts_with('[') { in_entry = line == "[Desktop Entry]"; continue; }
        if !in_entry { continue; }
        if line.eq_ignore_ascii_case("NoDisplay=true") { return None; }
        if name.is_none() && let Some(v) = line.strip_prefix("Name=") { name = Some(v.trim().into()); }
        if exec.is_none() && let Some(v) = line.strip_prefix("Exec=") { exec = first_exec_token(v).and_then(|t| exe_basename(&t)); }
    }
    Some(InstalledApp { name: name?, process_match: exec? })
}
