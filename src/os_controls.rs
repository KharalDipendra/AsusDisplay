//! Cross-platform OS display & desktop helpers:
//! OS HDR toggle, manual/auto rotation, refresh rate, taskbar auto-hide, OS themes, cursor monitor.

use serde::{Deserialize, Serialize};

use crate::Result;

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
pub struct ScreenRect {
    pub x: i32,
    pub y: i32,
    pub width: i32,
    pub height: i32,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct DisplayOsInfo {
    pub id: String,
    pub name: String,
    pub bounds: ScreenRect,
    pub work_area: ScreenRect,
    pub width: u32,
    pub height: u32,
    pub refresh_hz: u32,
    pub orientation_deg: u16,
    pub hdr_supported: bool,
    pub hdr_enabled: bool,
    pub primary: bool,
}

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
pub struct OsThemes {
    pub system_light: bool,
    pub app_light: bool,
}

pub fn query_displays() -> Vec<DisplayOsInfo> {
    platform::query_displays()
}

pub fn set_hdr(display_id: &str, enable: bool) -> Result<()> {
    platform::set_hdr(display_id, enable)
}

pub fn rotate_display(display_id: &str, connector: Option<&str>, degrees: u16) -> Result<()> {
    platform::rotate_display(display_id, connector, degrees)
}

pub fn set_refresh_rate(display_id: &str, hz: u32) -> Result<()> {
    platform::set_refresh_rate(display_id, hz)
}

pub fn get_taskbar_autohide() -> Result<bool> {
    platform::get_taskbar_autohide()
}

pub fn set_taskbar_autohide(enable: bool) -> Result<()> {
    platform::set_taskbar_autohide(enable)
}

pub fn get_os_themes() -> OsThemes {
    platform::get_os_themes()
}

pub fn set_system_light_theme(light: bool) -> Result<()> {
    platform::set_system_light_theme(light)
}

pub fn set_app_light_theme(light: bool) -> Result<()> {
    platform::set_app_light_theme(light)
}

pub fn monitor_id_under_cursor() -> Option<String> {
    platform::monitor_id_under_cursor()
}

/// Maps VCP `0xAA` raw value (`1..=4` or `0xF0..=0xF3`) to clockwise degrees.
pub fn vcp_aa_to_degrees(raw: u16) -> Option<u16> {
    match raw & 0xFF {
        1 | 0xF1 => Some(0),
        2 | 0xF3 => Some(90),
        3 | 0xF2 => Some(180),
        4 | 0xF0 => Some(270),
        _ => None,
    }
}

#[cfg(windows)]
mod platform {
    use std::mem::{size_of, zeroed};
    use std::ptr::{null, null_mut};

    use windows_sys::Win32::Devices::Display::*;
    use windows_sys::Win32::Foundation::{LPARAM, POINT, RECT};
    use windows_sys::Win32::Graphics::Gdi::*;
    use windows_sys::Win32::System::Registry::*;
    use windows_sys::Win32::UI::Shell::{ABM_GETSTATE, ABM_SETSTATE, ABS_AUTOHIDE, APPBARDATA, SHAppBarMessage};
    use windows_sys::Win32::UI::WindowsAndMessaging::{
        GetCursorPos, HWND_BROADCAST, SMTO_ABORTIFHUNG, SendMessageTimeoutW, WM_SETTINGCHANGE,
    };

    use super::{DisplayOsInfo, OsThemes, ScreenRect};
    use crate::Result;

    fn wide(s: &str) -> Vec<u16> {
        s.encode_utf16().chain([0]).collect()
    }

    fn from_wide(s: &[u16]) -> String {
        String::from_utf16_lossy(&s[..s.iter().position(|&c| c == 0).unwrap_or(s.len())])
    }

    fn hmonitors() -> Vec<HMONITOR> {
        unsafe extern "system" fn push(hm: HMONITOR, _: HDC, _: *mut RECT, list: LPARAM) -> i32 {
            // SAFETY: `list` lives for the duration of `EnumDisplayMonitors`.
            unsafe { (*(list as *mut Vec<HMONITOR>)).push(hm) };
            1
        }
        let mut out = Vec::new();
        unsafe { EnumDisplayMonitors(null_mut(), null(), Some(push), &raw mut out as LPARAM) };
        out
    }

    fn rect_to_screen(r: RECT) -> ScreenRect {
        ScreenRect {
            x: r.left,
            y: r.top,
            width: r.right - r.left,
            height: r.bottom - r.top,
        }
    }

    fn hdr_info_map() -> std::collections::HashMap<String, (bool, bool, DISPLAYCONFIG_PATH_TARGET_INFO)> {
        let mut map = std::collections::HashMap::new();
        unsafe {
            let (mut pc, mut mc) = (0u32, 0u32);
            if GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &mut pc, &mut mc) != 0 {
                return map;
            }
            let mut paths = vec![zeroed::<DISPLAYCONFIG_PATH_INFO>(); pc as usize];
            let mut modes = vec![zeroed::<DISPLAYCONFIG_MODE_INFO>(); mc as usize];
            if QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &mut pc, paths.as_mut_ptr(), &mut mc, modes.as_mut_ptr(), null_mut()) != 0 {
                return map;
            }
            for p in &paths[..pc as usize] {
                let mut src: DISPLAYCONFIG_SOURCE_DEVICE_NAME = zeroed();
                src.header.r#type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
                src.header.size = size_of::<DISPLAYCONFIG_SOURCE_DEVICE_NAME>() as u32;
                src.header.adapterId = p.sourceInfo.adapterId;
                src.header.id = p.sourceInfo.id;
                if DisplayConfigGetDeviceInfo(&mut src.header) != 0 {
                    continue;
                }
                let gdi = from_wide(&src.viewGdiDeviceName);
                let mut adv: DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO = zeroed();
                adv.header.r#type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
                adv.header.size = size_of::<DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO>() as u32;
                adv.header.adapterId = p.targetInfo.adapterId;
                adv.header.id = p.targetInfo.id;
                let (supported, enabled) = if DisplayConfigGetDeviceInfo(&mut adv.header) == 0 {
                    let bits = adv.Anonymous.value;
                    (bits & 0x01 != 0, bits & 0x02 != 0)
                } else {
                    (false, false)
                };
                map.insert(gdi, (supported, enabled, p.targetInfo));
            }
        }
        map
    }

    pub fn query_displays() -> Vec<DisplayOsInfo> {
        let hdr_map = hdr_info_map();
        let mut out = Vec::new();
        for hm in hmonitors() {
            unsafe {
                let mut info: MONITORINFOEXW = zeroed();
                info.monitorInfo.cbSize = size_of::<MONITORINFOEXW>() as u32;
                if GetMonitorInfoW(hm, (&raw mut info).cast()) == 0 {
                    continue;
                }
                let id = from_wide(&info.szDevice);
                let mut dm: DEVMODEW = zeroed();
                dm.dmSize = size_of::<DEVMODEW>() as u16;
                let _ = EnumDisplaySettingsW(info.szDevice.as_ptr(), ENUM_CURRENT_SETTINGS, &mut dm);
                let deg = match dm.Anonymous1.Anonymous2.dmDisplayOrientation {
                    DMDO_90 => 90,
                    DMDO_180 => 180,
                    DMDO_270 => 270,
                    _ => 0,
                };
                let (hdr_supported, hdr_enabled, _) = hdr_map.get(&id).copied().unwrap_or((false, false, zeroed()));
                out.push(DisplayOsInfo {
                    name: id.clone(),
                    id,
                    bounds: rect_to_screen(info.monitorInfo.rcMonitor),
                    work_area: rect_to_screen(info.monitorInfo.rcWork),
                    width: dm.dmPelsWidth,
                    height: dm.dmPelsHeight,
                    refresh_hz: dm.dmDisplayFrequency,
                    orientation_deg: deg,
                    hdr_supported,
                    hdr_enabled,
                    primary: info.monitorInfo.dwFlags & 1 != 0,
                });
            }
        }
        out
    }

    pub fn set_hdr(display_id: &str, enable: bool) -> Result<()> {
        let base_id = display_id.split('#').next().unwrap_or(display_id);
        let hdr_map = hdr_info_map();
        let (supported, _, target) = hdr_map
            .get(base_id)
            .copied()
            .ok_or_else(|| format!("display path '{display_id}' not found"))?;
        if !supported {
            return Err("monitor or output does not support Windows HDR".into());
        }
        unsafe {
            let mut req: DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE = zeroed();
            req.header.r#type = DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE;
            req.header.size = size_of::<DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE>() as u32;
            req.header.adapterId = target.adapterId;
            req.header.id = target.id;
            req.Anonymous.value = u32::from(enable);
            let rc = DisplayConfigSetDeviceInfo(&req.header);
            if rc != 0 {
                return Err(format!("DisplayConfigSetDeviceInfo failed ({rc})"));
            }
        }
        Ok(())
    }

    pub fn rotate_display(display_id: &str, _connector: Option<&str>, degrees: u16) -> Result<()> {
        let base_id = display_id.split('#').next().unwrap_or(display_id);
        let target_orient = match degrees % 360 {
            0 => DMDO_DEFAULT,
            90 => DMDO_90,
            180 => DMDO_180,
            270 => DMDO_270,
            other => return Err(format!("unsupported orientation: {other}")),
        };
        let dev = wide(base_id);
        unsafe {
            let mut dm: DEVMODEW = zeroed();
            dm.dmSize = size_of::<DEVMODEW>() as u16;
            if EnumDisplaySettingsW(dev.as_ptr(), ENUM_CURRENT_SETTINGS, &mut dm) == 0 {
                return Err(format!("EnumDisplaySettingsW failed for {base_id}"));
            }
            let cur_portrait = matches!(dm.Anonymous1.Anonymous2.dmDisplayOrientation, DMDO_90 | DMDO_270);
            let new_portrait = matches!(target_orient, DMDO_90 | DMDO_270);
            if cur_portrait != new_portrait {
                std::mem::swap(&mut dm.dmPelsWidth, &mut dm.dmPelsHeight);
            }
            dm.Anonymous1.Anonymous2.dmDisplayOrientation = target_orient;
            dm.dmFields |= DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
            let rc = ChangeDisplaySettingsExW(dev.as_ptr(), &dm, null_mut(), CDS_UPDATEREGISTRY, null());
            if rc != DISP_CHANGE_SUCCESSFUL {
                return Err(format!("ChangeDisplaySettingsExW failed ({rc})"));
            }
        }
        Ok(())
    }

    pub fn set_refresh_rate(display_id: &str, hz: u32) -> Result<()> {
        let base_id = display_id.split('#').next().unwrap_or(display_id);
        let dev = wide(base_id);
        unsafe {
            let mut dm: DEVMODEW = zeroed();
            dm.dmSize = size_of::<DEVMODEW>() as u16;
            if EnumDisplaySettingsW(dev.as_ptr(), ENUM_CURRENT_SETTINGS, &mut dm) == 0 {
                return Err(format!("EnumDisplaySettingsW failed for {base_id}"));
            }
            dm.dmDisplayFrequency = hz;
            dm.dmFields |= DM_DISPLAYFREQUENCY;
            let rc = ChangeDisplaySettingsExW(dev.as_ptr(), &dm, null_mut(), CDS_UPDATEREGISTRY, null());
            if rc != DISP_CHANGE_SUCCESSFUL {
                return Err(format!("ChangeDisplaySettingsExW failed ({rc})"));
            }
        }
        Ok(())
    }

    pub fn get_taskbar_autohide() -> Result<bool> {
        let mut abd: APPBARDATA = unsafe { zeroed() };
        abd.cbSize = size_of::<APPBARDATA>() as u32;
        let state = unsafe { SHAppBarMessage(ABM_GETSTATE, &mut abd) };
        Ok((state as u32 & ABS_AUTOHIDE) != 0)
    }

    pub fn set_taskbar_autohide(enable: bool) -> Result<()> {
        let mut abd: APPBARDATA = unsafe { zeroed() };
        abd.cbSize = size_of::<APPBARDATA>() as u32;
        abd.lParam = if enable { ABS_AUTOHIDE as isize } else { 0 };
        unsafe { SHAppBarMessage(ABM_SETSTATE, &mut abd) };
        Ok(())
    }

    const PERSONALIZE_SUBKEY: &str = r"SOFTWARE\Microsoft\Windows\CurrentVersion\Themes\Personalize";

    fn read_dword(name: &str) -> u32 {
        let sub = wide(PERSONALIZE_SUBKEY);
        let val = wide(name);
        let mut out: u32 = 1;
        let mut sz = size_of::<u32>() as u32;
        unsafe {
            let _ = RegGetValueW(
                HKEY_CURRENT_USER,
                sub.as_ptr(),
                val.as_ptr(),
                RRF_RT_REG_DWORD,
                null_mut(),
                (&raw mut out).cast(),
                &mut sz,
            );
        }
        out
    }

    fn write_dword(name: &str, data: u32) -> Result<()> {
        let sub = wide(PERSONALIZE_SUBKEY);
        let val = wide(name);
        unsafe {
            let mut hkey: HKEY = null_mut();
            let err = RegOpenKeyExW(HKEY_CURRENT_USER, sub.as_ptr(), 0, KEY_SET_VALUE, &mut hkey);
            if err != 0 {
                return Err(format!("RegOpenKeyExW failed ({err})"));
            }
            let rc = RegSetValueExW(hkey, val.as_ptr(), 0, REG_DWORD, (&raw const data).cast(), size_of::<u32>() as u32);
            RegCloseKey(hkey);
            if rc != 0 {
                return Err(format!("RegSetValueExW failed ({rc})"));
            }
            let param = wide("ImmersiveColorSet");
            let mut res = 0usize;
            SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, param.as_ptr() as isize, SMTO_ABORTIFHUNG, 500, &mut res);
        }
        Ok(())
    }

    pub fn get_os_themes() -> OsThemes {
        OsThemes {
            system_light: read_dword("SystemUsesLightTheme") != 0,
            app_light: read_dword("AppsUseLightTheme") != 0,
        }
    }

    pub fn set_system_light_theme(light: bool) -> Result<()> {
        write_dword("SystemUsesLightTheme", u32::from(light))
    }

    pub fn set_app_light_theme(light: bool) -> Result<()> {
        write_dword("AppsUseLightTheme", u32::from(light))
    }

    pub fn monitor_id_under_cursor() -> Option<String> {
        unsafe {
            let mut pt: POINT = zeroed();
            if GetCursorPos(&mut pt) == 0 {
                return None;
            }
            let hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            if hm.is_null() {
                return None;
            }
            let mut info: MONITORINFOEXW = zeroed();
            info.monitorInfo.cbSize = size_of::<MONITORINFOEXW>() as u32;
            (GetMonitorInfoW(hm, (&raw mut info).cast()) != 0).then(|| from_wide(&info.szDevice))
        }
    }
}

#[cfg(target_os = "linux")]
mod platform {
    use std::process::Command;

    use super::{DisplayOsInfo, OsThemes, ScreenRect};
    use crate::Result;

    fn run(cmd: &str, args: &[&str]) -> Option<String> {
        let out = Command::new(cmd).args(args).output().ok()?;
        out.status.success().then(|| String::from_utf8_lossy(&out.stdout).into_owned())
    }

    pub fn query_displays() -> Vec<DisplayOsInfo> {
        if let Some(json) = run("hyprctl", &["monitors", "-j"])
            && let Ok(val) = serde_json::from_str::<serde_json::Value>(&json)
            && let Some(arr) = val.as_array()
        {
            return arr
                .iter()
                .filter_map(|m| {
                    let name = m.get("name")?.as_str()?.to_string();
                    let w = m.get("width")?.as_u64()? as u32;
                    let h = m.get("height")?.as_u64()? as u32;
                    let x = m.get("x").and_then(|v| v.as_i64()).unwrap_or(0) as i32;
                    let y = m.get("y").and_then(|v| v.as_i64()).unwrap_or(0) as i32;
                    let hz = m.get("refreshRate").and_then(|v| v.as_f64()).unwrap_or(60.0).round() as u32;
                    let t = m.get("transform").and_then(|v| v.as_u64()).unwrap_or(0);
                    let deg = match t { 1 => 90, 2 => 180, 3 => 270, _ => 0 };
                    let bounds = ScreenRect { x, y, width: w as i32, height: h as i32 };
                    Some(DisplayOsInfo {
                        id: name.clone(),
                        name,
                        bounds,
                        work_area: bounds,
                        width: w,
                        height: h,
                        refresh_hz: hz,
                        orientation_deg: deg,
                        hdr_supported: false,
                        hdr_enabled: false,
                        primary: m.get("focused").and_then(|v| v.as_bool()).unwrap_or(false),
                    })
                })
                .collect();
        }
        // Fallback: parse `xrandr --query` connected lines.
        let mut out = Vec::new();
        if let Some(txt) = run("xrandr", &["--query"]) {
            for line in txt.lines() {
                if !line.contains(" connected") {
                    continue;
                }
                let name = line.split_whitespace().next().unwrap_or_default().to_string();
                let mut bounds = ScreenRect { x: 0, y: 0, width: 1920, height: 1080 };
                for tok in line.split_whitespace() {
                    if let Some((wh, xy)) = tok.split_once('+')
                        && let Some((w, h)) = wh.split_once('x')
                        && let (Ok(w), Ok(h)) = (w.parse::<i32>(), h.parse::<i32>())
                    {
                        let mut parts = xy.split('+');
                        let x = parts.next().and_then(|s| s.parse().ok()).unwrap_or(0);
                        let y = parts.next().and_then(|s| s.parse().ok()).unwrap_or(0);
                        bounds = ScreenRect { x, y, width: w, height: h };
                        break;
                    }
                }
                out.push(DisplayOsInfo {
                    id: name.clone(),
                    name,
                    bounds,
                    work_area: bounds,
                    width: bounds.width as u32,
                    height: bounds.height as u32,
                    refresh_hz: 60,
                    orientation_deg: 0,
                    hdr_supported: false,
                    hdr_enabled: false,
                    primary: line.contains(" primary "),
                });
            }
        }
        out
    }

    pub fn set_hdr(display_id: &str, enable: bool) -> Result<()> {
        let mode = if enable { "enable" } else { "disable" };
        let arg = format!("output.{display_id}.hdr.{mode}");
        if run("kscreen-doctor", &[&arg]).is_some() {
            return Ok(());
        }
        Err("OS HDR toggling on Linux currently requires KDE Plasma (kscreen-doctor)".into())
    }

    pub fn rotate_display(_display_id: &str, connector: Option<&str>, degrees: u16) -> Result<()> {
        let conn = connector.ok_or_else(|| "missing connector name for Linux rotation".to_string())?;
        let (xrandr_rot, kscreen_rot, hypr_transform) = match degrees % 360 {
            0 => ("normal", "none", "0"),
            90 => ("right", "right", "1"),
            180 => ("inverted", "inverted", "2"),
            270 => ("left", "left", "3"),
            other => return Err(format!("unsupported orientation: {other}")),
        };
        if run("xrandr", &["--output", conn, "--rotate", xrandr_rot]).is_some()
            || run("kscreen-doctor", &[&format!("output.{conn}.rotation.{kscreen_rot}")]).is_some()
            || run("hyprctl", &["keyword", "monitor", &format!("{conn},preferred,auto,1,transform,{hypr_transform}")]).is_some()
        {
            return Ok(());
        }
        Err(format!("couldn't rotate {conn} (tried xrandr, kscreen-doctor, hyprctl)"))
    }

    pub fn set_refresh_rate(display_id: &str, hz: u32) -> Result<()> {
        if run("xrandr", &["--output", display_id, "--rate", &hz.to_string()]).is_some() {
            return Ok(());
        }
        Err(format!("couldn't set refresh rate to {hz}Hz on {display_id}"))
    }

    pub fn get_taskbar_autohide() -> Result<bool> {
        Err("Taskbar auto-hide toggle is Windows-only".into())
    }

    pub fn set_taskbar_autohide(_enable: bool) -> Result<()> {
        Err("Taskbar auto-hide toggle is Windows-only".into())
    }

    pub fn get_os_themes() -> OsThemes {
        let dark = run("gsettings", &["get", "org.gnome.desktop.interface", "color-scheme"])
            .is_some_and(|s| s.contains("prefer-dark"));
        OsThemes { system_light: !dark, app_light: !dark }
    }

    pub fn set_system_light_theme(light: bool) -> Result<()> {
        set_app_light_theme(light)
    }

    pub fn set_app_light_theme(light: bool) -> Result<()> {
        let scheme = if light { "default" } else { "prefer-dark" };
        if run("gsettings", &["set", "org.gnome.desktop.interface", "color-scheme", scheme]).is_some() {
            return Ok(());
        }
        let plasma = if light { "org.kde.breeze.desktop" } else { "org.kde.breezedark.desktop" };
        if run("plasma-apply-colorscheme", &[plasma]).is_some() {
            return Ok(());
        }
        Err("OS theme toggle requires GNOME gsettings or KDE plasma-apply-colorscheme".into())
    }

    pub fn monitor_id_under_cursor() -> Option<String> {
        if let Some(json) = run("hyprctl", &["activeworkspace", "-j"])
            && let Ok(val) = serde_json::from_str::<serde_json::Value>(&json)
        {
            return val.get("monitor").and_then(|v| v.as_str()).map(str::to_string);
        }
        None
    }
}

#[cfg(not(any(windows, target_os = "linux")))]
mod platform {
    use super::*;
    pub fn query_displays() -> Vec<DisplayOsInfo> { Vec::new() }
    pub fn set_hdr(_: &str, _: bool) -> Result<()> { Err("unsupported OS".into()) }
    pub fn rotate_display(_: &str, _: Option<&str>, _: u16) -> Result<()> { Err("unsupported OS".into()) }
    pub fn set_refresh_rate(_: &str, _: u32) -> Result<()> { Err("unsupported OS".into()) }
    pub fn get_taskbar_autohide() -> Result<bool> { Err("unsupported OS".into()) }
    pub fn set_taskbar_autohide(_: bool) -> Result<()> { Err("unsupported OS".into()) }
    pub fn get_os_themes() -> OsThemes { OsThemes { system_light: false, app_light: false } }
    pub fn set_system_light_theme(_: bool) -> Result<()> { Err("unsupported OS".into()) }
    pub fn set_app_light_theme(_: bool) -> Result<()> { Err("unsupported OS".into()) }
    pub fn monitor_id_under_cursor() -> Option<String> { None }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn maps_vcp_aa_orientations() {
        assert_eq!(vcp_aa_to_degrees(1), Some(0));
        assert_eq!(vcp_aa_to_degrees(0xF1), Some(0));
        assert_eq!(vcp_aa_to_degrees(2), Some(90));
        assert_eq!(vcp_aa_to_degrees(0xF3), Some(90));
        assert_eq!(vcp_aa_to_degrees(3), Some(180));
        assert_eq!(vcp_aa_to_degrees(0xF2), Some(180));
        assert_eq!(vcp_aa_to_degrees(4), Some(270));
        assert_eq!(vcp_aa_to_degrees(0xF0), Some(270));
        assert_eq!(vcp_aa_to_degrees(254), None);
    }
}
