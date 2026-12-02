//! MultiScreen / MultiFrame 13-template window snapping (`MultiFrameWindow.xaml.cs` / `MultiScreen.xaml.cs`).
//! Computes exact zone rectangles (including 21:9 ultrawide and 32:9 super-ultrawide adaptations).

use std::fs;
use std::path::PathBuf;

use serde::{Deserialize, Serialize};

use crate::Result;
use crate::os_controls::ScreenRect;

fn default_favorites() -> [u8; 3] {
    [1, 2, 13]
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct MultiFrameConfig {
    #[serde(default)]
    pub enabled: bool,
    #[serde(default = "default_favorites")]
    pub favorites: [u8; 3],
}

impl Default for MultiFrameConfig {
    fn default() -> Self {
        Self {
            enabled: false,
            favorites: default_favorites(),
        }
    }
}

fn config_path() -> PathBuf {
    crate::config_dir().join("multiframe.json")
}

pub fn load_config() -> MultiFrameConfig {
    fs::read_to_string(config_path())
        .ok()
        .and_then(|t| serde_json::from_str(&t).ok())
        .unwrap_or_default()
}

pub fn save_config(cfg: &MultiFrameConfig) -> Result<()> {
    let path = config_path();
    let json = serde_json::to_string_pretty(cfg).map_err(|e| e.to_string())?;
    fs::write(&path, json).map_err(|e| format!("{}: {e}", path.display()))
}

pub fn layout_name(id: u8) -> &'static str {
    match id {
        1 => "Top / Bottom",
        2 => "Left / Right",
        3 => "2/3 Left + 1/3 Right",
        4 => "1/3 Left + 2/3 Right",
        5 => "2/3 Top + 1/3 Bottom",
        6 => "1/3 Top + 2/3 Bottom",
        7 => "Left 2 Quarters + Right Half",
        8 => "Left Half + Right 2 Quarters",
        9 => "Top Half + Bottom 2 Quarters",
        10 => "Top 2 Quarters + Bottom Half",
        11 => "3 Vertical Columns",
        12 => "3 Horizontal Rows",
        13 => "4 Quarters Grid",
        _ => "Full Screen",
    }
}

fn rect(x: i32, y: i32, w: i32, h: i32) -> ScreenRect {
    ScreenRect { x, y, width: w.max(1), height: h.max(1) }
}

/// Computes the snap rectangles for layout `1..=13` (`0` = full screen) inside `work_area`.
pub fn layout_zones(layout: u8, wa: ScreenRect) -> Vec<ScreenRect> {
    let (x, y, w, h) = (wa.x, wa.y, wa.width.max(1), wa.height.max(1));
    let aspect = f64::from(w) / f64::from(h);
    let hw = w / 2;
    let hh = h / 2;

    match layout {
        1 => vec![rect(x, y, w, hh), rect(x, y + hh, w, h - hh)],
        2 => vec![rect(x, y, hw, h), rect(x + hw, y, w - hw, h)],
        3 => {
            let left = if (2.2..3.4).contains(&aspect) { w * 16 / 21 } else { w * 2 / 3 };
            vec![rect(x, y, left, h), rect(x + left, y, w - left, h)]
        }
        4 => {
            let left = if (2.2..3.4).contains(&aspect) { w * 5 / 21 } else { w / 3 };
            vec![rect(x, y, left, h), rect(x + left, y, w - left, h)]
        }
        5 => {
            let top = h * 2 / 3;
            vec![rect(x, y, w, top), rect(x, y + top, w, h - top)]
        }
        6 => {
            let top = h / 3;
            vec![rect(x, y, w, top), rect(x, y + top, w, h - top)]
        }
        7 => vec![
            rect(x, y, hw, hh),
            rect(x, y + hh, hw, h - hh),
            rect(x + hw, y, w - hw, h),
        ],
        8 => vec![
            rect(x, y, hw, h),
            rect(x + hw, y, w - hw, hh),
            rect(x + hw, y + hh, w - hw, h - hh),
        ],
        9 => vec![
            rect(x, y, w, hh),
            rect(x, y + hh, hw, h - hh),
            rect(x + hw, y + hh, w - hw, h - hh),
        ],
        10 => vec![
            rect(x, y, hw, hh),
            rect(x + hw, y, w - hw, hh),
            rect(x, y + hh, w, h - hh),
        ],
        11 => {
            if aspect >= 3.4 {
                let c1 = w / 4;
                let c2 = w / 2;
                vec![rect(x, y, c1, h), rect(x + c1, y, c2, h), rect(x + c1 + c2, y, w - c1 - c2, h)]
            } else {
                let c = w / 3;
                vec![rect(x, y, c, h), rect(x + c, y, c, h), rect(x + 2 * c, y, w - 2 * c, h)]
            }
        }
        12 => {
            let r = h / 3;
            vec![rect(x, y, w, r), rect(x, y + r, w, r), rect(x, y + 2 * r, w, h - 2 * r)]
        }
        13 => vec![
            rect(x, y, hw, hh),
            rect(x + hw, y, w - hw, hh),
            rect(x, y + hh, hw, h - hh),
            rect(x + hw, y + hh, w - hw, h - hh),
        ],
        _ => vec![wa],
    }
}

/// Snaps a specific OS window handle (`HWND` on Windows) or the foreground window on Linux.
pub fn snap_window_to_rect(hwnd_raw: usize, target: ScreenRect) -> Result<()> {
    #[cfg(windows)]
    {
        use windows_sys::Win32::Foundation::HWND;
        use windows_sys::Win32::UI::WindowsAndMessaging::{
            GetForegroundWindow, IsZoomed, MoveWindow, SW_RESTORE, ShowWindow,
        };

        unsafe {
            let hwnd: HWND = if hwnd_raw == 0 {
                GetForegroundWindow()
            } else {
                hwnd_raw as HWND
            };
            if hwnd.is_null() {
                return Err("no target window to snap".into());
            }
            if IsZoomed(hwnd) != 0 {
                ShowWindow(hwnd, SW_RESTORE);
            }
            let ok = MoveWindow(hwnd, target.x, target.y, target.width, target.height, 1);
            if ok == 0 {
                return Err("MoveWindow failed for target window".into());
            }
        }
        Ok(())
    }
    #[cfg(target_os = "linux")]
    {
        let _ = hwnd_raw;
        let run = |cmd: &str, args: &[&str]| {
            std::process::Command::new(cmd).args(args).output().is_ok_and(|o| o.status.success())
        };
        if run(
            "wmctrl",
            &[
                "-r",
                ":ACTIVE:",
                "-e",
                &format!("0,{},{},{},{}", target.x, target.y, target.width, target.height),
            ],
        ) || (run("xdotool", &["getactivewindow", "windowmove", &target.x.to_string(), &target.y.to_string()])
            && run("xdotool", &["getactivewindow", "windowsize", &target.width.to_string(), &target.height.to_string()]))
            || run(
                "hyprctl",
                &[
                    "--batch",
                    &format!(
                        "dispatch movewindowpixel exact {} {}; dispatch resizewindowpixel exact {} {}",
                        target.x, target.y, target.width, target.height
                    ),
                ],
            )
        {
            return Ok(());
        }
        Err("Window snapping on Linux requires X11 (wmctrl/xdotool) or Hyprland (hyprctl)".into())
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (hwnd_raw, target);
        Err("unsupported OS".into())
    }
}

pub fn snap_active_zone(work_area: ScreenRect, layout: u8, zone: usize) -> Result<ScreenRect> {
    let zones = layout_zones(layout, work_area);
    let target = zones
        .get(zone)
        .copied()
        .ok_or_else(|| format!("zone {zone} out of range for layout {layout}"))?;
    snap_window_to_rect(0, target)?;
    Ok(target)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn all_13_layouts_partition_work_area() {
        let wa = ScreenRect { x: 0, y: 0, width: 2560, height: 1440 };
        for id in 1..=13 {
            let zones = layout_zones(id, wa);
            assert!(zones.len() >= 2 && zones.len() <= 4, "layout {id}");
            let area: i64 = zones.iter().map(|r| i64::from(r.width) * i64::from(r.height)).sum();
            assert_eq!(area, i64::from(wa.width) * i64::from(wa.height), "layout {id} area mismatch");
        }
        // 21:9 adaptation for layout 3 (16/21 + 5/21).
        let uw = ScreenRect { x: 0, y: 0, width: 3440, height: 1440 };
        let z3 = layout_zones(3, uw);
        assert_eq!(z3[0].width, 3440 * 16 / 21);
        // 32:9 adaptation for layout 11 (1/4 + 2/4 + 1/4).
        let suw = ScreenRect { x: 0, y: 0, width: 5120, height: 1440 };
        let z11 = layout_zones(11, suw);
        assert_eq!((z11[0].width, z11[1].width, z11[2].width), (1280, 2560, 1280));
    }
}
