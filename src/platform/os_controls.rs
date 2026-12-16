//! Cross-platform OS display, HDR, rotation, taskbar auto-hide, theme, and cursor-monitor helpers.

use serde::{Deserialize, Serialize};
use crate::protocol::Result;

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
pub struct ScreenRect { pub x: i32, pub y: i32, pub width: i32, pub height: i32 }

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct DisplayOsInfo {
    pub id: String, pub name: String, pub bounds: ScreenRect, pub work_area: ScreenRect,
    pub width: u32, pub height: u32, pub refresh_hz: u32, pub orientation_deg: u16,
    pub hdr_supported: bool, pub hdr_enabled: bool, pub primary: bool,
}
pub type OsDisplay = DisplayOsInfo;

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
pub struct OsThemes { pub system_light: bool, pub app_light: bool }
pub type OsThemeState = OsThemes;

pub fn query_displays() -> Vec<DisplayOsInfo> { os::query_displays() }
pub fn set_hdr(id: &str, enable: bool) -> Result<()> { os::set_hdr(id, enable) }
pub fn rotate_display(id: &str, conn: Option<&str>, deg: u16) -> Result<()> { os::rotate_display(id, conn, deg) }
#[inline] pub fn set_rotation(id: &str, conn: Option<&str>, deg: u16) -> Result<()> { rotate_display(id, conn, deg) }
pub fn get_taskbar_autohide() -> Result<bool> { os::get_taskbar_autohide() }
#[inline] pub fn taskbar_autohide() -> Result<bool> { get_taskbar_autohide() }
pub fn set_taskbar_autohide(enable: bool) -> Result<()> { os::set_taskbar_autohide(enable) }
pub fn get_os_themes() -> OsThemes { os::get_os_themes() }
#[inline] pub fn os_theme_state() -> OsThemes { get_os_themes() }
pub fn set_system_light_theme(light: bool) -> Result<()> { os::set_system_light_theme(light) }
pub fn set_app_light_theme(light: bool) -> Result<()> { os::set_app_light_theme(light) }
pub fn set_os_theme(sys: bool, app: bool) -> Result<()> { set_system_light_theme(sys)?; set_app_light_theme(app) }
pub fn monitor_id_under_cursor() -> Option<String> { os::monitor_id_under_cursor() }
#[inline] pub fn monitor_under_cursor() -> Option<String> { monitor_id_under_cursor() }
pub fn vcp_aa_to_degrees(raw: u16) -> Option<u16> {
    match raw & 0xFF { 1 | 0xF1 => Some(0), 2 | 0xF3 => Some(90), 3 | 0xF2 => Some(180), 4 | 0xF0 => Some(270), _ => None }
}

#[cfg(windows)]
mod os {
    use std::collections::HashMap;
    use std::mem::{size_of, zeroed};
    use std::ptr::{null, null_mut};
    use windows_sys::Win32::Devices::Display::*;
    use windows_sys::Win32::Foundation::{POINT, RECT};
    use windows_sys::Win32::Graphics::Gdi::*;
    use windows_sys::Win32::System::Registry::*;
    use windows_sys::Win32::UI::Shell::{ABM_GETSTATE, ABM_SETSTATE, ABS_AUTOHIDE, APPBARDATA, SHAppBarMessage};
    use windows_sys::Win32::UI::WindowsAndMessaging::{GetCursorPos, HWND_BROADCAST, SMTO_ABORTIFHUNG, SendMessageTimeoutW, WM_SETTINGCHANGE};

    use super::{DisplayOsInfo, OsThemes, ScreenRect};
    use crate::platform::win::{active_display_paths, enum_hmonitors, from_wide, monitor_info, wide};
    use crate::protocol::Result;

    const PERSONALIZE: &str = r"SOFTWARE\Microsoft\Windows\CurrentVersion\Themes\Personalize";
    fn rect(r: RECT) -> ScreenRect { ScreenRect { x: r.left, y: r.top, width: r.right - r.left, height: r.bottom - r.top } }

    fn hdr_info_map() -> HashMap<String, (bool, bool, DISPLAYCONFIG_PATH_TARGET_INFO)> {
        active_display_paths().into_iter().map(|a| {
            let (s, e) = unsafe {
                let mut adv: DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO = zeroed();
                adv.header.r#type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
                adv.header.size = size_of::<DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO>() as u32;
                adv.header.adapterId = a.path.targetInfo.adapterId;
                adv.header.id = a.path.targetInfo.id;
                if DisplayConfigGetDeviceInfo(&mut adv.header) == 0 { (adv.Anonymous.value & 1 != 0, adv.Anonymous.value & 2 != 0) } else { (false, false) }
            };
            (a.gdi_name, (s, e, a.path.targetInfo))
        }).collect()
    }

    pub fn query_displays() -> Vec<DisplayOsInfo> {
        let hdr = hdr_info_map();
        enum_hmonitors().into_iter().filter_map(|hm| {
            let info = unsafe { monitor_info(hm) }?;
            let id = from_wide(&info.szDevice);
            let dm = unsafe {
                let mut dm: DEVMODEW = zeroed();
                dm.dmSize = size_of::<DEVMODEW>() as u16;
                let _ = EnumDisplaySettingsW(info.szDevice.as_ptr(), ENUM_CURRENT_SETTINGS, &mut dm);
                dm
            };
            let deg = match unsafe { dm.Anonymous1.Anonymous2.dmDisplayOrientation } { DMDO_90 => 90, DMDO_180 => 180, DMDO_270 => 270, _ => 0 };
            let (hdr_supported, hdr_enabled) = hdr.get(&id).map(|&(s, e, _)| (s, e)).unwrap_or((false, false));
            Some(DisplayOsInfo {
                name: id.clone(), id, bounds: rect(info.monitorInfo.rcMonitor), work_area: rect(info.monitorInfo.rcWork),
                width: dm.dmPelsWidth, height: dm.dmPelsHeight, refresh_hz: dm.dmDisplayFrequency,
                orientation_deg: deg, hdr_supported, hdr_enabled, primary: info.monitorInfo.dwFlags & 1 != 0,
            })
        }).collect()
    }

    pub fn set_hdr(display_id: &str, enable: bool) -> Result<()> {
        let base = display_id.split('#').next().unwrap_or(display_id);
        let (sup, _, target) = hdr_info_map().get(base).copied().ok_or_else(|| format!("display path '{display_id}' not found"))?;
        if !sup { return Err("monitor or output does not support Windows HDR".into()); }
        let rc = unsafe {
            let mut req: DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE = zeroed();
            req.header.r#type = DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE;
            req.header.size = size_of::<DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE>() as u32;
            req.header.adapterId = target.adapterId;
            req.header.id = target.id;
            req.Anonymous.value = u32::from(enable);
            DisplayConfigSetDeviceInfo(&req.header)
        };
        if rc != 0 { Err(format!("DisplayConfigSetDeviceInfo failed ({rc})")) } else { Ok(()) }
    }

    pub fn rotate_display(display_id: &str, _: Option<&str>, degrees: u16) -> Result<()> {
        let base = display_id.split('#').next().unwrap_or(display_id);
        let target = match degrees % 360 { 0 => DMDO_DEFAULT, 90 => DMDO_90, 180 => DMDO_180, 270 => DMDO_270, o => return Err(format!("unsupported orientation: {o}")) };
        let dev = wide(base);
        unsafe {
            let mut dm: DEVMODEW = zeroed();
            dm.dmSize = size_of::<DEVMODEW>() as u16;
            if EnumDisplaySettingsW(dev.as_ptr(), ENUM_CURRENT_SETTINGS, &mut dm) == 0 { return Err(format!("EnumDisplaySettingsW failed for {base}")); }
            if matches!(dm.Anonymous1.Anonymous2.dmDisplayOrientation, DMDO_90 | DMDO_270) != matches!(target, DMDO_90 | DMDO_270) {
                std::mem::swap(&mut dm.dmPelsWidth, &mut dm.dmPelsHeight);
            }
            dm.Anonymous1.Anonymous2.dmDisplayOrientation = target;
            dm.dmFields |= DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
            let rc = ChangeDisplaySettingsExW(dev.as_ptr(), &dm, null_mut(), CDS_UPDATEREGISTRY, null());
            if rc != DISP_CHANGE_SUCCESSFUL { return Err(format!("ChangeDisplaySettingsExW failed ({rc})")); }
        }
        Ok(())
    }

    pub fn get_taskbar_autohide() -> Result<bool> {
        let mut abd: APPBARDATA = unsafe { zeroed() };
        abd.cbSize = size_of::<APPBARDATA>() as u32;
        Ok((unsafe { SHAppBarMessage(ABM_GETSTATE, &mut abd) } as u32 & ABS_AUTOHIDE) != 0)
    }
    pub fn set_taskbar_autohide(enable: bool) -> Result<()> {
        let mut abd: APPBARDATA = unsafe { zeroed() };
        abd.cbSize = size_of::<APPBARDATA>() as u32;
        abd.lParam = if enable { ABS_AUTOHIDE as isize } else { 0 };
        unsafe { SHAppBarMessage(ABM_SETSTATE, &mut abd) };
        Ok(())
    }

    fn read_dword(name: &str) -> u32 {
        let (sub, val, mut out, mut sz) = (wide(PERSONALIZE), wide(name), 1u32, 4u32);
        unsafe { let _ = RegGetValueW(HKEY_CURRENT_USER, sub.as_ptr(), val.as_ptr(), RRF_RT_REG_DWORD, null_mut(), (&raw mut out).cast(), &mut sz); }
        out
    }
    fn write_dword(name: &str, data: u32) -> Result<()> {
        let (sub, val) = (wide(PERSONALIZE), wide(name));
        unsafe {
            let mut hkey: HKEY = null_mut();
            let err = RegOpenKeyExW(HKEY_CURRENT_USER, sub.as_ptr(), 0, KEY_SET_VALUE, &mut hkey);
            if err != 0 { return Err(format!("RegOpenKeyExW failed ({err})")); }
            let rc = RegSetValueExW(hkey, val.as_ptr(), 0, REG_DWORD, (&raw const data).cast(), 4);
            RegCloseKey(hkey);
            if rc != 0 { return Err(format!("RegSetValueExW failed ({rc})")); }
            let (p, mut res) = (wide("ImmersiveColorSet"), 0usize);
            SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, p.as_ptr() as isize, SMTO_ABORTIFHUNG, 500, &mut res);
        }
        Ok(())
    }
    pub fn get_os_themes() -> OsThemes { OsThemes { system_light: read_dword("SystemUsesLightTheme") != 0, app_light: read_dword("AppsUseLightTheme") != 0 } }
    pub fn set_system_light_theme(light: bool) -> Result<()> { write_dword("SystemUsesLightTheme", u32::from(light)) }
    pub fn set_app_light_theme(light: bool) -> Result<()> { write_dword("AppsUseLightTheme", u32::from(light)) }
    pub fn monitor_id_under_cursor() -> Option<String> {
        unsafe {
            let mut pt: POINT = zeroed();
            if GetCursorPos(&mut pt) == 0 { return None; }
            let hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            (!hm.is_null()).then(|| monitor_info(hm).map(|i| from_wide(&i.szDevice))).flatten()
        }
    }
}

#[cfg(target_os = "linux")]
mod os {
    use super::{DisplayOsInfo, OsThemes, ScreenRect};
    use crate::platform::unix::run_cmd;
    use crate::protocol::Result;

    pub fn query_displays() -> Vec<DisplayOsInfo> {
        if let Some(json) = run_cmd("hyprctl", &["monitors", "-j"]) && let Ok(val) = serde_json::from_str::<serde_json::Value>(&json) && let Some(arr) = val.as_array() {
            return arr.iter().filter_map(|m| {
                let name = m.get("name")?.as_str()?.to_string();
                let (w, h) = (m.get("width")?.as_u64()? as u32, m.get("height")?.as_u64()? as u32);
                let (x, y) = (m.get("x").and_then(|v| v.as_i64()).unwrap_or(0) as i32, m.get("y").and_then(|v| v.as_i64()).unwrap_or(0) as i32);
                let hz = m.get("refreshRate").and_then(|v| v.as_f64()).unwrap_or(60.0).round() as u32;
                let deg = match m.get("transform").and_then(|v| v.as_u64()).unwrap_or(0) { 1 => 90, 2 => 180, 3 => 270, _ => 0 };
                let bounds = ScreenRect { x, y, width: w as i32, height: h as i32 };
                Some(DisplayOsInfo { id: name.clone(), name, bounds, work_area: bounds, width: w, height: h, refresh_hz: hz, orientation_deg: deg, hdr_supported: false, hdr_enabled: false, primary: m.get("focused").and_then(|v| v.as_bool()).unwrap_or(false) })
            }).collect();
        }
        let mut out = Vec::new();
        if let Some(txt) = run_cmd("xrandr", &["--query"]) {
            for line in txt.lines().filter(|l| l.contains(" connected")) {
                let name = line.split_whitespace().next().unwrap_or_default().to_string();
                let mut b = ScreenRect { x: 0, y: 0, width: 1920, height: 1080 };
                for tok in line.split_whitespace() {
                    if let Some((wh, xy)) = tok.split_once('+') && let Some((w, h)) = wh.split_once('x') && let (Ok(w), Ok(h)) = (w.parse::<i32>(), h.parse::<i32>()) {
                        let mut p = xy.split('+');
                        b = ScreenRect { x: p.next().and_then(|s| s.parse().ok()).unwrap_or(0), y: p.next().and_then(|s| s.parse().ok()).unwrap_or(0), width: w, height: h };
                        break;
                    }
                }
                out.push(DisplayOsInfo { id: name.clone(), name, bounds: b, work_area: b, width: b.width as u32, height: b.height as u32, refresh_hz: 60, orientation_deg: 0, hdr_supported: false, hdr_enabled: false, primary: line.contains(" primary ") });
            }
        }
        out
    }

    pub fn set_hdr(id: &str, on: bool) -> Result<()> {
        run_cmd("kscreen-doctor", &[&format!("output.{id}.hdr.{}", if on { "enable" } else { "disable" })]).map(|_| ()).ok_or_else(|| "OS HDR toggling on Linux currently requires KDE Plasma (kscreen-doctor)".into())
    }
    pub fn rotate_display(_: &str, conn: Option<&str>, deg: u16) -> Result<()> {
        let c = conn.ok_or("missing connector name for Linux rotation")?;
        let (xr, ks, hy) = match deg % 360 { 0 => ("normal", "none", "0"), 90 => ("right", "right", "1"), 180 => ("inverted", "inverted", "2"), 270 => ("left", "left", "3"), o => return Err(format!("unsupported orientation: {o}")) };
        if run_cmd("xrandr", &["--output", c, "--rotate", xr]).is_some() || run_cmd("kscreen-doctor", &[&format!("output.{c}.rotation.{ks}")]).is_some() || run_cmd("hyprctl", &["keyword", "monitor", &format!("{c},preferred,auto,1,transform,{hy}")]).is_some() { Ok(()) }
        else { Err(format!("couldn't rotate {c} (tried xrandr, kscreen-doctor, hyprctl)")) }
    }
    pub fn get_taskbar_autohide() -> Result<bool> { Err("Taskbar auto-hide toggle is Windows-only".into()) }
    pub fn set_taskbar_autohide(_: bool) -> Result<()> { Err("Taskbar auto-hide toggle is Windows-only".into()) }
    pub fn get_os_themes() -> OsThemes {
        let dark = run_cmd("gsettings", &["get", "org.gnome.desktop.interface", "color-scheme"]).is_some_and(|s| s.contains("prefer-dark"));
        OsThemes { system_light: !dark, app_light: !dark }
    }
    pub fn set_system_light_theme(light: bool) -> Result<()> { set_app_light_theme(light) }
    pub fn set_app_light_theme(light: bool) -> Result<()> {
        if run_cmd("gsettings", &["set", "org.gnome.desktop.interface", "color-scheme", if light { "default" } else { "prefer-dark" }]).is_some()
            || run_cmd("plasma-apply-colorscheme", &[if light { "org.kde.breeze.desktop" } else { "org.kde.breezedark.desktop" }]).is_some() { Ok(()) }
        else { Err("OS theme toggle requires GNOME gsettings or KDE plasma-apply-colorscheme".into()) }
    }
    pub fn monitor_id_under_cursor() -> Option<String> {
        serde_json::from_str::<serde_json::Value>(&run_cmd("hyprctl", &["activeworkspace", "-j"])?).ok()?.get("monitor")?.as_str().map(str::to_string)
    }
}
