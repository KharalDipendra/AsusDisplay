use std::collections::HashSet;
use std::fs;

use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct AppRule {
    pub id: String,
    pub name: String,
    /// Case-insensitive process executable or window substring match (e.g. "cs2", "mpv", "blender", "code")
    pub process_match: String,
    /// Target VCP 0xDC/0xE3 picture mode value (e.g. 2 = Game/FPS, 3 = Cinema, 1 = sRGB)
    pub target_mode: Option<u16>,
    /// Optional saved profile name to apply instead of just 0xDC/0xE3
    pub target_profile: Option<String>,
    /// Optional per-rule monitor model override (e.g. "XG27ACDMS").
    #[serde(default)]
    pub monitor: Option<String>,
    pub enabled: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct AppSyncConfig {
    pub enabled: bool,
    pub poll_interval_ms: u64,
    /// Fallback mode when no rule matches
    pub default_mode: Option<u16>,
    /// Monitor target: `None` = active monitor, `Some("all")` = every monitor, or a monitor model name.
    #[serde(default)]
    pub target_monitor: Option<String>,
    /// Only trigger a monitor rule when the foreground window is actually on that monitor.
    #[serde(default)]
    pub only_when_on_monitor: bool,
    pub rules: Vec<AppRule>,
}

impl Default for AppSyncConfig {
    fn default() -> Self {
        Self {
            enabled: false,
            poll_interval_ms: 2000,
            default_mode: None,
            target_monitor: None,
            only_when_on_monitor: false,
            rules: Vec::new(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct InstalledApp {
    pub name: String,
    pub process_match: String,
}

pub fn load_appsync_config() -> AppSyncConfig {
    let path = crate::config_dir().join("appsync.json");
    let Ok(text) = fs::read_to_string(path) else {
        return AppSyncConfig::default();
    };
    serde_json::from_str(&text).unwrap_or_default()
}

pub fn save_appsync_config(cfg: &AppSyncConfig) -> Result<(), String> {
    let path = crate::config_dir().join("appsync.json");
    let json = serde_json::to_string_pretty(cfg).map_err(|e| e.to_string())?;
    fs::write(&path, json).map_err(|e| format!("{}: {e}", path.display()))
}

/// Extract a lowercase executable basename from a native or Wine/Proton path.
#[cfg(any(target_os = "linux", test))]
fn exe_basename(arg: &str) -> Option<String> {
    let trimmed = arg.trim();
    if trimmed.is_empty() {
        return None;
    }
    let name = trimmed.rsplit(['/', '\\']).next().unwrap_or(trimmed).trim();
    (!name.is_empty()).then(|| name.to_ascii_lowercase())
}

#[cfg(target_os = "linux")]
pub fn running_apps_with_monitor() -> (Option<String>, Option<String>, Vec<String>) {
    let fg = linux_foreground_process();
    (fg, None, list_running_processes())
}

#[cfg(target_os = "linux")]
fn linux_foreground_process() -> Option<String> {
    let run = |cmd: &str, args: &[&str]| -> Option<String> {
        let out = std::process::Command::new(cmd).args(args).output().ok()?;
        out.status.success().then(|| String::from_utf8_lossy(&out.stdout).into_owned())
    };
    if let Some(json) = run("hyprctl", &["activewindow", "-j"])
        && let Ok(val) = serde_json::from_str::<serde_json::Value>(&json)
        && let Some(class) = val.get("class").and_then(|v| v.as_str()).filter(|s| !s.is_empty())
    {
        return Some(class.to_ascii_lowercase());
    }
    if let Some(pid_out) = run("xdotool", &["getwindowfocus", "getwindowpid"])
        && let Ok(pid) = pid_out.trim().parse::<u32>()
        && let Ok(comm) = fs::read_to_string(format!("/proc/{pid}/comm"))
    {
        let s = comm.trim().to_ascii_lowercase();
        if !s.is_empty() {
            return Some(s);
        }
    }
    None
}

#[cfg(target_os = "linux")]
pub fn running_apps() -> (Option<String>, Vec<String>) {
    let (fg, _, procs) = running_apps_with_monitor();
    (fg, procs)
}

#[cfg(target_os = "linux")]
pub fn list_running_processes() -> Vec<String> {
    let Ok(entries) = fs::read_dir("/proc") else {
        return Vec::new();
    };
    let mut seen = HashSet::new();
    let mut out = Vec::new();
    let mut push = |name: String| {
        if !name.is_empty() && seen.insert(name.clone()) {
            out.push(name);
        }
    };
    for entry in entries.flatten() {
        let name = entry.file_name();
        let Some(pid_str) = name.to_str() else {
            continue;
        };
        if !pid_str.bytes().all(|b| b.is_ascii_digit()) {
            continue;
        }
        let path = entry.path();
        if let Ok(comm) = fs::read_to_string(path.join("comm")) {
            push(comm.trim().to_ascii_lowercase());
        }
        // `/proc/<pid>/comm` is truncated to 15 bytes by the kernel; also inspect `exe` and `cmdline`
        // so long binary names and Wine/Proton `.exe` targets match reliably.
        if let Ok(exe) = fs::read_link(path.join("exe"))
            && let Some(base) = exe.file_name().and_then(|s| s.to_str()).and_then(exe_basename)
        {
            push(base);
        }
        if let Ok(cmdline) = fs::read(path.join("cmdline"))
            && let Some(first) = cmdline.split(|&b| b == 0).next()
            && let Ok(arg0) = std::str::from_utf8(first)
            && let Some(base) = exe_basename(arg0)
        {
            push(base);
        }
    }
    out
}

#[cfg(windows)]
pub fn running_apps() -> (Option<String>, Vec<String>) {
    let (fg, _, procs) = running_apps_with_monitor();
    (fg, procs)
}

#[cfg(windows)]
pub fn running_apps_with_monitor() -> (Option<String>, Option<String>, Vec<String>) {
    use std::mem::{size_of, zeroed};
    use windows_sys::Win32::Foundation::{CloseHandle, INVALID_HANDLE_VALUE};
    use windows_sys::Win32::Graphics::Gdi::{
        GetMonitorInfoW, MONITOR_DEFAULTTONEAREST, MONITORINFOEXW, MonitorFromWindow,
    };
    use windows_sys::Win32::System::Diagnostics::ToolHelp::{
        CreateToolhelp32Snapshot, PROCESSENTRY32W, Process32FirstW, Process32NextW,
        TH32CS_SNAPPROCESS,
    };
    use windows_sys::Win32::UI::WindowsAndMessaging::{
        GetForegroundWindow, GetWindowThreadProcessId,
    };

    // SAFETY: GetForegroundWindow and GetWindowThreadProcessId take a valid HWND or null.
    let mut fg_pid = 0u32;
    let mut fg_monitor: Option<String> = None;
    unsafe {
        let hwnd = GetForegroundWindow();
        if !hwnd.is_null() {
            GetWindowThreadProcessId(hwnd, &mut fg_pid);
            let hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            if !hm.is_null() {
                let mut mi: MONITORINFOEXW = zeroed();
                mi.monitorInfo.cbSize = size_of::<MONITORINFOEXW>() as u32;
                if GetMonitorInfoW(hm, (&raw mut mi).cast()) != 0 {
                    let len = mi.szDevice.iter().position(|&c| c == 0).unwrap_or(mi.szDevice.len());
                    let dev = String::from_utf16_lossy(&mi.szDevice[..len]);
                    if !dev.is_empty() {
                        fg_monitor = Some(dev);
                    }
                }
            }
        }
    }

    // SAFETY: TH32CS_SNAPPROCESS snapshot handle is checked against INVALID_HANDLE_VALUE and closed.
    let snap = unsafe { CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) };
    if snap == INVALID_HANDLE_VALUE {
        return (None, fg_monitor, Vec::new());
    }

    let mut entry: PROCESSENTRY32W = unsafe { zeroed() };
    entry.dwSize = size_of::<PROCESSENTRY32W>() as u32;

    let mut fg_exe: Option<String> = None;
    let mut others = Vec::new();

    // SAFETY: `entry` is properly initialized with `dwSize` set.
    let mut has_next = unsafe { Process32FirstW(snap, &mut entry) } != 0;
    while has_next {
        let len = entry
            .szExeFile
            .iter()
            .position(|&c| c == 0)
            .unwrap_or(entry.szExeFile.len());
        let exe = String::from_utf16_lossy(&entry.szExeFile[..len]).to_ascii_lowercase();
        if !exe.is_empty() {
            if fg_pid != 0 && entry.th32ProcessID == fg_pid {
                fg_exe = Some(exe);
            } else {
                others.push(exe);
            }
        }
        has_next = unsafe { Process32NextW(snap, &mut entry) } != 0;
    }

    // SAFETY: `snap` is a valid snapshot handle.
    unsafe { CloseHandle(snap) };

    let mut seen = HashSet::new();
    let mut out = Vec::new();
    if let Some(fg) = &fg_exe
        && seen.insert(fg.clone())
    {
        out.push(fg.clone());
    }
    for exe in others {
        if seen.insert(exe.clone()) {
            out.push(exe);
        }
    }
    (fg_exe, fg_monitor, out)
}

#[cfg(windows)]
pub fn list_running_processes() -> Vec<String> {
    running_apps().1
}

fn rule_matches_process(rule: &AppRule, proc_name: &str) -> bool {
    let needle = rule.process_match.trim().to_ascii_lowercase();
    if needle.is_empty() {
        return false;
    }
    let needle_stem = needle.strip_suffix(".exe").unwrap_or(&needle);
    let p = proc_name.trim().to_ascii_lowercase();
    if p.is_empty() {
        return false;
    }
    let stem = p.strip_suffix(".exe").unwrap_or(&p);
    p == needle || stem == needle || stem == needle_stem || p.contains(&needle)
}

pub fn match_active_rule<'a>(config: &'a AppSyncConfig, processes: &[String]) -> Option<&'a AppRule> {
    config
        .rules
        .iter()
        .filter(|r| r.enabled)
        .find(|rule| processes.iter().any(|p| rule_matches_process(rule, p)))
}

/// Like [`match_active_rule`], but prefers a rule matching the currently focused foreground app
/// over background processes.
pub fn match_active_rule_with_foreground<'a>(
    config: &'a AppSyncConfig,
    foreground: Option<&str>,
    processes: &[String],
) -> Option<&'a AppRule> {
    if let Some(fg) = foreground
        && let Some(rule) = config
            .rules
            .iter()
            .filter(|r| r.enabled)
            .find(|rule| rule_matches_process(rule, fg))
    {
        return Some(rule);
    }
    match_active_rule(config, processes)
}

/// Discovers installed desktop apps (`.desktop` entries on Linux, Start Menu + running apps on Windows).
pub fn discover_installed_apps() -> Vec<InstalledApp> {
    let mut seen = HashSet::new();
    let mut apps = Vec::new();
    let mut push = |name: String, proc_match: String| {
        let key = proc_match.trim().to_ascii_lowercase();
        if !key.is_empty() && seen.insert(key.clone()) {
            apps.push(InstalledApp { name, process_match: key });
        }
    };

    #[cfg(target_os = "linux")]
    {
        let mut dirs = vec![std::path::PathBuf::from("/usr/share/applications")];
        if let Some(home) = std::env::var_os("HOME").filter(|s| !s.is_empty()) {
            dirs.push(std::path::PathBuf::from(home).join(".local/share/applications"));
        }
        for dir in dirs {
            let Ok(entries) = fs::read_dir(dir) else { continue };
            for entry in entries.flatten() {
                let p = entry.path();
                if p.extension().and_then(|s| s.to_str()) != Some("desktop") {
                    continue;
                }
                if let Ok(text) = fs::read_to_string(&p)
                    && let Some(app) = parse_desktop_entry(&text)
                {
                    push(app.name, app.process_match);
                }
            }
        }
    }

    #[cfg(windows)]
    {
        let mut roots = Vec::new();
        if let Some(pd) = std::env::var_os("ProgramData") {
            roots.push(std::path::PathBuf::from(pd).join(r"Microsoft\Windows\Start Menu\Programs"));
        }
        if let Some(ad) = std::env::var_os("APPDATA") {
            roots.push(std::path::PathBuf::from(ad).join(r"Microsoft\Windows\Start Menu\Programs"));
        }
        let mut stack = roots;
        while let Some(dir) = stack.pop() {
            let Ok(entries) = fs::read_dir(&dir) else { continue };
            for entry in entries.flatten() {
                let p = entry.path();
                if p.is_dir() {
                    stack.push(p);
                } else if p.extension().and_then(|e| e.to_str()).is_some_and(|e| e.eq_ignore_ascii_case("lnk"))
                    && let Some(stem) = p.file_stem().and_then(|s| s.to_str())
                {
                    push(stem.to_string(), stem.to_ascii_lowercase());
                }
            }
        }
    }

    for proc in list_running_processes() {
        let stem = proc.strip_suffix(".exe").unwrap_or(&proc);
        if stem.len() >= 2 {
            push(stem.to_string(), stem.to_string());
        }
    }
    apps.sort_by_key(|a| a.name.to_lowercase());
    apps
}

#[cfg(any(target_os = "linux", test))]
fn parse_desktop_entry(text: &str) -> Option<InstalledApp> {
    let mut name = None;
    let mut exec = None;
    let mut no_display = false;
    let mut in_entry = false;
    for line in text.lines() {
        let t = line.trim();
        if t.starts_with('[') {
            in_entry = t == "[Desktop Entry]";
            continue;
        }
        if !in_entry {
            continue;
        }
        if t.eq_ignore_ascii_case("NoDisplay=true") {
            no_display = true;
        } else if name.is_none()
            && let Some(v) = t.strip_prefix("Name=")
        {
            name = Some(v.trim().to_string());
        } else if exec.is_none()
            && let Some(v) = t.strip_prefix("Exec=")
        {
            // Skip env vars (`env FOO=1 bar`) and strip %u/%F placeholders.
            let bin = v
                .split_whitespace()
                .find(|tok| *tok != "env" && !tok.contains('='))
                .and_then(exe_basename);
            exec = bin;
        }
    }
    if no_display {
        return None;
    }
    Some(InstalledApp { name: name?, process_match: exec? })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rule(id: &str, process_match: &str, enabled: bool) -> AppRule {
        AppRule {
            id: id.into(),
            name: id.into(),
            process_match: process_match.into(),
            target_mode: Some(5),
            target_profile: None,
            monitor: None,
            enabled,
        }
    }

    #[test]
    fn match_active_rule_respects_enabled_and_matching_modes() {
        let cfg = AppSyncConfig {
            enabled: true,
            poll_interval_ms: 2000,
            default_mode: Some(4),
            target_monitor: None,
            only_when_on_monitor: false,
            rules: vec![
                rule("disabled", "cs2", false),
                rule("game", "  CS2 ", true),
                rule("editor", "code", true),
                rule("video", "mpv.exe", true),
            ],
        };

        // Stem match: "cs2" matches "cs2.exe" and skips disabled rule.
        let procs = vec!["explorer.exe".into(), "cs2.exe".into()];
        assert_eq!(match_active_rule(&cfg, &procs).map(|r| r.id.as_str()), Some("game"));

        // Substring match: "code" matches "code-insiders.exe".
        let procs = vec!["Code-Insiders.exe".into()];
        assert_eq!(match_active_rule(&cfg, &procs).map(|r| r.id.as_str()), Some("editor"));

        // Cross-platform stem match: "mpv.exe" rule matches Linux "mpv".
        let procs = vec!["mpv".into()];
        assert_eq!(match_active_rule(&cfg, &procs).map(|r| r.id.as_str()), Some("video"));

        // Empty process_match never matches.
        let empty_rule_cfg = AppSyncConfig {
            rules: vec![rule("empty", "   ", true)],
            ..Default::default()
        };
        assert!(match_active_rule(&empty_rule_cfg, &procs).is_none());

        // No match returns None.
        let none_procs = vec!["firefox.exe".into()];
        assert!(match_active_rule(&cfg, &none_procs).is_none());
    }

    #[test]
    fn foreground_rule_takes_priority_over_earlier_background_rule() {
        let cfg = AppSyncConfig {
            enabled: true,
            poll_interval_ms: 2000,
            default_mode: Some(4),
            target_monitor: None,
            only_when_on_monitor: false,
            rules: vec![rule("editor", "code", true), rule("game", "cs2", true)],
        };
        let procs = vec!["cs2.exe".into(), "code.exe".into()];
        assert_eq!(
            match_active_rule_with_foreground(&cfg, Some("cs2.exe"), &procs).map(|r| r.id.as_str()),
            Some("game")
        );
        // Falls back to background process when foreground app has no rule.
        assert_eq!(
            match_active_rule_with_foreground(&cfg, Some("explorer.exe"), &procs).map(|r| r.id.as_str()),
            Some("editor")
        );
    }

    #[test]
    fn desktop_entry_parser_extracts_name_and_exec() {
        let txt = "[Desktop Entry]\nName=Blender\nExec=/usr/bin/blender %f\nType=Application\n";
        let app = parse_desktop_entry(txt).unwrap();
        assert_eq!(app.name, "Blender");
        assert_eq!(app.process_match, "blender");
    }

    #[test]
    fn exe_basename_handles_unix_and_wine_paths() {
        assert_eq!(exe_basename("/usr/bin/Cyberpunk2077"), Some("cyberpunk2077".into()));
        assert_eq!(
            exe_basename(r"Z:\games\Cyberpunk 2077\bin\x64\Cyberpunk2077.exe"),
            Some("cyberpunk2077.exe".into())
        );
        assert_eq!(exe_basename("  "), None);
    }
}
