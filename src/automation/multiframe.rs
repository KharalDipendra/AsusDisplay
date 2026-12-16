//! MultiScreen / MultiFrame 13-template window snapping with overflow-safe exact partitioning.

use serde::{Deserialize, Serialize};
use crate::{platform::{load_json, os_controls::ScreenRect, save_json}, protocol::Result};

fn default_favorites() -> [u8; 3] { [1, 2, 13] }

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct MultiFrameConfig { #[serde(default)] pub enabled: bool, #[serde(default = "default_favorites")] pub favorites: [u8; 3] }

impl Default for MultiFrameConfig { fn default() -> Self { Self { enabled: false, favorites: default_favorites() } } }

pub fn load_config() -> MultiFrameConfig { load_json("multiframe.json") }
pub fn save_config(cfg: &MultiFrameConfig) -> Result<()> { save_json("multiframe.json", cfg) }

pub fn layout_name(id: u8) -> &'static str {
    match id {
        1 => "Top / Bottom", 2 => "Left / Right", 3 => "2/3 Left + 1/3 Right", 4 => "1/3 Left + 2/3 Right",
        5 => "2/3 Top + 1/3 Bottom", 6 => "1/3 Top + 2/3 Bottom", 7 => "Left 2 Quarters + Right Half",
        8 => "Left Half + Right 2 Quarters", 9 => "Top Half + Bottom 2 Quarters", 10 => "Top 2 Quarters + Bottom Half",
        11 => "3 Vertical Columns", 12 => "3 Horizontal Rows", 13 => "4 Quarters Grid", _ => "Full Screen",
    }
}

#[inline]
fn rect(x: i32, dx: i64, y: i32, dy: i64, w: i64, h: i64) -> ScreenRect {
    ScreenRect {
        x: x.saturating_add(dx.clamp(0, i64::from(i32::MAX)) as i32), y: y.saturating_add(dy.clamp(0, i64::from(i32::MAX)) as i32),
        width: w.clamp(1, i64::from(i32::MAX)) as i32, height: h.clamp(1, i64::from(i32::MAX)) as i32,
    }
}

/// Computes positive-size, pairwise-disjoint snap rectangles partitioning `wa` for layouts `1..=13`.
pub fn layout_zones(layout: u8, wa: ScreenRect) -> Vec<ScreenRect> {
    let (x, y, w, h) = (wa.x, wa.y, i64::from(wa.width).max(1), i64::from(wa.height).max(1));
    if w < 5 || h < 3 { return vec![rect(x, 0, y, 0, w, h)]; }
    let (aspect, hw, hh) = (w as f64 / h as f64, w / 2, h / 2);
    match layout {
        1 => vec![rect(x, 0, y, 0, w, hh), rect(x, 0, y, hh, w, h - hh)],
        2 => vec![rect(x, 0, y, 0, hw, h), rect(x, hw, y, 0, w - hw, h)],
        3 => { let l = if (2.2..3.4).contains(&aspect) { w * 16 / 21 } else { w * 2 / 3 }; vec![rect(x, 0, y, 0, l, h), rect(x, l, y, 0, w - l, h)] }
        4 => { let l = if (2.2..3.4).contains(&aspect) { w * 5 / 21 } else { w / 3 }; vec![rect(x, 0, y, 0, l, h), rect(x, l, y, 0, w - l, h)] }
        5 => { let t = h * 2 / 3; vec![rect(x, 0, y, 0, w, t), rect(x, 0, y, t, w, h - t)] }
        6 => { let t = h / 3; vec![rect(x, 0, y, 0, w, t), rect(x, 0, y, t, w, h - t)] }
        7 => vec![rect(x, 0, y, 0, hw, hh), rect(x, 0, y, hh, hw, h - hh), rect(x, hw, y, 0, w - hw, h)],
        8 => vec![rect(x, 0, y, 0, hw, h), rect(x, hw, y, 0, w - hw, hh), rect(x, hw, y, hh, w - hw, h - hh)],
        9 => vec![rect(x, 0, y, 0, w, hh), rect(x, 0, y, hh, hw, h - hh), rect(x, hw, y, hh, w - hw, h - hh)],
        10 => vec![rect(x, 0, y, 0, hw, hh), rect(x, hw, y, 0, w - hw, hh), rect(x, 0, y, hh, w, h - hh)],
        11 => { let (c1, c2) = if aspect >= 3.4 { (w / 4, w / 2) } else { (w / 3, w / 3) }; vec![rect(x, 0, y, 0, c1, h), rect(x, c1, y, 0, c2, h), rect(x, c1 + c2, y, 0, w - c1 - c2, h)] }
        12 => { let r = h / 3; vec![rect(x, 0, y, 0, w, r), rect(x, 0, y, r, w, r), rect(x, 0, y, 2 * r, w, h - 2 * r)] }
        13 => vec![rect(x, 0, y, 0, hw, hh), rect(x, hw, y, 0, w - hw, hh), rect(x, 0, y, hh, hw, h - hh), rect(x, hw, y, hh, w - hw, h - hh)],
        _ => vec![rect(x, 0, y, 0, w, h)],
    }
}

pub fn snap_window_to_rect(hwnd_raw: usize, target: ScreenRect) -> Result<()> {
    #[cfg(windows)]
    {
        use windows_sys::Win32::{Foundation::HWND, UI::WindowsAndMessaging::{GetForegroundWindow, IsZoomed, MoveWindow, SW_RESTORE, ShowWindow}};
        // SAFETY: `hwnd` is null-checked before Win32 calls.
        unsafe {
            let hwnd: HWND = if hwnd_raw == 0 { GetForegroundWindow() } else { hwnd_raw as HWND };
            if hwnd.is_null() { return Err("no target window to snap".into()); }
            if IsZoomed(hwnd) != 0 { ShowWindow(hwnd, SW_RESTORE); }
            if MoveWindow(hwnd, target.x, target.y, target.width, target.height, 1) == 0 { return Err("MoveWindow failed for target window".into()); }
        }
        Ok(())
    }
    #[cfg(target_os = "linux")]
    {
        use crate::platform::unix::run_cmd;
        let _ = hwnd_raw;
        let geom = format!("0,{},{},{},{}", target.x, target.y, target.width, target.height);
        let hypr = format!("dispatch movewindowpixel exact {} {}; dispatch resizewindowpixel exact {} {}", target.x, target.y, target.width, target.height);
        if run_cmd("wmctrl", &["-r", ":ACTIVE:", "-e", &geom]).is_some()
            || (run_cmd("xdotool", &["getactivewindow", "windowmove", &target.x.to_string(), &target.y.to_string()]).is_some()
                && run_cmd("xdotool", &["getactivewindow", "windowsize", &target.width.to_string(), &target.height.to_string()]).is_some())
            || run_cmd("hyprctl", &["--batch", &hypr]).is_some()
        { return Ok(()); }
        Err("Window snapping on Linux requires X11 (wmctrl/xdotool) or Hyprland (hyprctl)".into())
    }
}

pub fn snap_active_zone(work_area: ScreenRect, layout: u8, zone: usize) -> Result<ScreenRect> {
    let target = layout_zones(layout, work_area).get(zone).copied().ok_or_else(|| format!("zone {zone} out of range for layout {layout}"))?;
    snap_window_to_rect(0, target)?;
    Ok(target)
}
