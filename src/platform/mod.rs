//! Layer 1: OS services, cached configuration directory, JSON persistence, IPC, ICC, and reports.

pub mod daemon_ipc;
pub mod icc;
pub mod os_controls;
pub mod report;

use std::ffi::OsString;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::Mutex;

use serde::{Serialize, de::DeserializeOwned};

use crate::protocol::Result;

type ConfigDirCache = Option<([Option<OsString>; 2], PathBuf)>;

fn env_key_and_dir() -> ([Option<OsString>; 2], PathBuf) {
    #[cfg(target_os = "linux")]
    let (a, b, fallback) = (
        std::env::var_os("XDG_CONFIG_HOME").filter(|v| !v.is_empty()),
        std::env::var_os("HOME").filter(|v| !v.is_empty()),
        PathBuf::from("/tmp/asusdisplay"),
    );
    #[cfg(windows)]
    let (a, b, fallback) = (
        std::env::var_os("APPDATA").filter(|v| !v.is_empty()),
        std::env::var_os("USERPROFILE").filter(|v| !v.is_empty()),
        std::env::temp_dir().join("asusdisplay"),
    );
    let dir = a.as_ref().map(PathBuf::from)
        .or_else(|| b.as_ref().map(|h| PathBuf::from(h).join(".config")))
        .map(|base| base.join("asusdisplay"))
        .unwrap_or(fallback);
    ([a, b], dir)
}

/// Cross-platform configuration directory for `asusdisplay`, cached by env vars.
pub fn config_dir() -> PathBuf {
    static CACHE: Mutex<ConfigDirCache> = Mutex::new(None);
    let (key, dir) = env_key_and_dir();
    let mut guard = CACHE.lock().unwrap_or_else(|e| e.into_inner());
    if let Some((ck, cd)) = guard.as_ref() && *ck == key { return cd.clone(); }
    let _ = fs::create_dir_all(&dir);
    *guard = Some((key, dir.clone()));
    dir
}

pub fn load_json<T: DeserializeOwned + Default>(filename: &str) -> T {
    fs::read_to_string(config_dir().join(filename)).ok()
        .and_then(|t| serde_json::from_str(&t).ok()).unwrap_or_default()
}
pub fn save_json<T: Serialize>(filename: &str, val: &T) -> Result<()> { write_json(&config_dir().join(filename), val) }
pub fn write_json<T: Serialize>(path: &Path, val: &T) -> Result<()> {
    if let Some(p) = path.parent().filter(|p| !p.as_os_str().is_empty()) {
        fs::create_dir_all(p).map_err(|e| format!("{}: {e}", p.display()))?;
    }
    let json = serde_json::to_string_pretty(val).map_err(|e| e.to_string())?;
    fs::write(path, json).map_err(|e| format!("{}: {e}", path.display()))
}

#[cfg(windows)]
pub mod win {
    use std::mem::{size_of, zeroed};
    use std::ptr::{null, null_mut};
    use windows_sys::Win32::Devices::Display::*;
    use windows_sys::Win32::Foundation::{LPARAM, RECT};
    use windows_sys::Win32::Graphics::Gdi::{EnumDisplayMonitors, GetMonitorInfoW, HDC, HMONITOR, MONITORINFOEXW};

    pub struct ActiveDisplayPath { pub gdi_name: String, pub path: DISPLAYCONFIG_PATH_INFO }

    pub fn wide(s: &str) -> Vec<u16> { s.encode_utf16().chain([0]).collect() }
    pub fn from_wide(s: &[u16]) -> String {
        String::from_utf16_lossy(&s[..s.iter().position(|&c| c == 0).unwrap_or(s.len())])
    }

    pub fn enum_hmonitors() -> Vec<HMONITOR> {
        unsafe extern "system" fn push(hm: HMONITOR, _: HDC, _: *mut RECT, list: LPARAM) -> i32 {
            // SAFETY: `list` points to the live `Vec<HMONITOR>` during synchronous `EnumDisplayMonitors`.
            unsafe { (*(list as *mut Vec<HMONITOR>)).push(hm) };
            1
        }
        let mut list = Vec::new();
        // SAFETY: callback runs synchronously during this call only.
        unsafe { EnumDisplayMonitors(null_mut(), null(), Some(push), &raw mut list as LPARAM) };
        list
    }
    #[inline] pub fn hmonitors() -> Vec<HMONITOR> { enum_hmonitors() }

    /// # Safety
    /// `hm` must be a valid `HMONITOR` handle obtained from Win32 display APIs.
    pub unsafe fn monitor_info(hm: HMONITOR) -> Option<MONITORINFOEXW> {
        // SAFETY: zeroed POD struct with `cbSize` set per Win32 docs; caller guarantees valid `hm`.
        unsafe {
            let mut info: MONITORINFOEXW = zeroed();
            info.monitorInfo.cbSize = size_of::<MONITORINFOEXW>() as u32;
            (GetMonitorInfoW(hm, (&raw mut info).cast()) != 0).then_some(info)
        }
    }

    pub fn active_display_paths() -> Vec<ActiveDisplayPath> {
        let mut out = Vec::new();
        // SAFETY: documented two-call QueryDisplayConfig pattern with POD buffers.
        unsafe {
            let (mut pc, mut mc) = (0u32, 0u32);
            if GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &mut pc, &mut mc) != 0 { return out; }
            let mut paths = vec![zeroed::<DISPLAYCONFIG_PATH_INFO>(); pc as usize];
            let mut modes = vec![zeroed::<DISPLAYCONFIG_MODE_INFO>(); mc as usize];
            if QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &mut pc, paths.as_mut_ptr(), &mut mc, modes.as_mut_ptr(), null_mut()) != 0 {
                return out;
            }
            for path in paths.into_iter().take(pc as usize) {
                let mut src: DISPLAYCONFIG_SOURCE_DEVICE_NAME = zeroed();
                src.header.r#type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
                src.header.size = size_of::<DISPLAYCONFIG_SOURCE_DEVICE_NAME>() as u32;
                src.header.adapterId = path.sourceInfo.adapterId;
                src.header.id = path.sourceInfo.id;
                if DisplayConfigGetDeviceInfo(&mut src.header) == 0 {
                    out.push(ActiveDisplayPath { gdi_name: from_wide(&src.viewGdiDeviceName), path });
                }
            }
        }
        out
    }
}

#[cfg(target_os = "linux")]
pub mod unix {
    pub fn run_cmd(prog: &str, args: &[&str]) -> Option<String> {
        let out = std::process::Command::new(prog).args(args).output().ok()?;
        out.status.success().then(|| String::from_utf8_lossy(&out.stdout).into_owned())
    }
}
