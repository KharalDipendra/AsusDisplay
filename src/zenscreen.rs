//! ZenScreen portable monitor battery & USB-PD power automation
//! ported from `ZenScreenPowerSavingManager.cs` (`1.4.1.0`).

use std::collections::HashMap;
use std::fs;
use std::path::PathBuf;

use serde::{Deserialize, Serialize};

fn default_battery_threshold() -> u8 {
    20
}
fn default_pd_out_threshold() -> u8 {
    20
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct ZenScreenConfig {
    #[serde(default)]
    pub battery_mode: bool,
    #[serde(default = "default_battery_threshold")]
    pub battery_threshold: u8,
    #[serde(default)]
    pub optimized_charging: bool,
    #[serde(default)]
    pub balanced_laptop_battery: bool,
    #[serde(default)]
    pub stop_pd_out: bool,
    #[serde(default = "default_pd_out_threshold")]
    pub stop_pd_out_threshold: u8,
    #[serde(default)]
    pub auto_dim: bool,
    #[serde(default)]
    pub reduce_refresh_on_battery: bool,
}

impl Default for ZenScreenConfig {
    fn default() -> Self {
        Self {
            battery_mode: false,
            battery_threshold: default_battery_threshold(),
            optimized_charging: false,
            balanced_laptop_battery: false,
            stop_pd_out: false,
            stop_pd_out_threshold: default_pd_out_threshold(),
            auto_dim: false,
            reduce_refresh_on_battery: false,
        }
    }
}

fn config_path() -> PathBuf {
    crate::config_dir().join("zenscreen.json")
}

pub fn load_config() -> ZenScreenConfig {
    fs::read_to_string(config_path())
        .ok()
        .and_then(|t| serde_json::from_str(&t).ok())
        .unwrap_or_default()
}

pub fn save_config(cfg: &ZenScreenConfig) -> crate::Result<()> {
    let path = config_path();
    let json = serde_json::to_string_pretty(cfg).map_err(|e| e.to_string())?;
    fs::write(&path, json).map_err(|e| format!("{}: {e}", path.display()))
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct HostPowerStatus {
    pub on_ac: bool,
    pub battery_percent: Option<u8>,
}

/// Queries the host PC / laptop AC & battery state.
pub fn host_power_status() -> HostPowerStatus {
    #[cfg(windows)]
    {
        use std::mem::zeroed;
        use windows_sys::Win32::System::Power::{GetSystemPowerStatus, SYSTEM_POWER_STATUS};

        let mut st: SYSTEM_POWER_STATUS = unsafe { zeroed() };
        if unsafe { GetSystemPowerStatus(&mut st) } != 0 {
            let pct = (st.BatteryLifePercent <= 100).then_some(st.BatteryLifePercent);
            return HostPowerStatus {
                on_ac: st.ACLineStatus == 1,
                battery_percent: pct,
            };
        }
    }
    #[cfg(target_os = "linux")]
    {
        if let Ok(entries) = fs::read_dir("/sys/class/power_supply") {
            let mut on_ac = true;
            let mut pct = None;
            for entry in entries.flatten() {
                let p = entry.path();
                let kind = fs::read_to_string(p.join("type")).unwrap_or_default();
                if kind.trim() == "Mains"
                    && let Ok(online) = fs::read_to_string(p.join("online"))
                {
                    on_ac = online.trim() == "1";
                }
                if kind.trim() == "Battery"
                    && pct.is_none()
                    && let Ok(cap) = fs::read_to_string(p.join("capacity"))
                    && let Ok(val) = cap.trim().parse::<u8>()
                {
                    pct = Some(val.min(100));
                }
            }
            if pct.is_some() {
                return HostPowerStatus { on_ac, battery_percent: pct };
            }
        }
    }
    HostPowerStatus {
        on_ac: true,
        battery_percent: None,
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ZenScreenAction {
    SetBrightness(u16),
    SetPdIn(u16),
    SetPdOut(u16),
}

#[derive(Debug, Default)]
pub struct ZenScreenRuntime {
    pub battery_mode_active: bool,
    pub saved_brightness: Option<u16>,
    pub optimized_paused_charging: bool,
    pub saved_pd_in: Option<u16>,
    pub pd_out_stopped: bool,
    pub auto_dimmed: bool,
    pub auto_dim_saved_brightness: Option<u16>,
}

#[derive(Debug, Default)]
pub struct ZenScreenController {
    per_monitor: HashMap<String, ZenScreenRuntime>,
}

impl ZenScreenController {
    pub fn runtime_mut(&mut self, id: &str) -> &mut ZenScreenRuntime {
        self.per_monitor.entry(id.to_string()).or_default()
    }
}

/// Pure decision function matching `ZenScreenPowerSavingManager` hysteresis rules.
pub fn evaluate_battery_step(
    cfg: &ZenScreenConfig,
    rt: &mut ZenScreenRuntime,
    mon_battery: Option<u16>,
    pd_in_current: Option<u16>,
    pd_in_caps: &[u16],
    cur_brightness: Option<u16>,
    host: HostPowerStatus,
) -> Vec<ZenScreenAction> {
    let mut actions = Vec::new();
    let min_pd = pd_in_caps.iter().copied().filter(|&v| v >= 0x0100).min().unwrap_or(0);
    let mid_pd = pd_in_caps.iter().copied().filter(|&v| v >= 0x0500).min().unwrap_or(min_pd);
    let max_pd = pd_in_caps.iter().copied().max().unwrap_or(0);

    // 1. Battery Mode: cap brightness to 50 when discharging below threshold.
    if cfg.battery_mode
        && let Some(batt) = mon_battery
    {
        let discharging = pd_in_current.unwrap_or(0) == 0;
        let thresh = u16::from(cfg.battery_threshold.clamp(10, 60));
        if discharging && batt <= thresh && !rt.battery_mode_active {
            rt.battery_mode_active = true;
            if let Some(b) = cur_brightness
                && b > 50
            {
                rt.saved_brightness = Some(b);
                actions.push(ZenScreenAction::SetBrightness(50));
            }
        } else if (!discharging || batt > thresh) && rt.battery_mode_active {
            rt.battery_mode_active = false;
            if let Some(prev) = rt.saved_brightness.take() {
                actions.push(ZenScreenAction::SetBrightness(prev));
            }
        }
    }

    // 2. Optimized Battery Charging: stop charging at >= 81%, resume at <= 70%.
    if cfg.optimized_charging
        && let Some(batt) = mon_battery
    {
        if batt >= 81 && !rt.optimized_paused_charging {
            rt.optimized_paused_charging = true;
            if rt.saved_pd_in.is_none() {
                rt.saved_pd_in = pd_in_current;
            }
            if min_pd > 0 && pd_in_current != Some(min_pd) {
                actions.push(ZenScreenAction::SetPdIn(min_pd));
            }
            actions.push(ZenScreenAction::SetPdIn(0));
        } else if batt <= 70 && rt.optimized_paused_charging {
            rt.optimized_paused_charging = false;
            if let Some(restore) = rt.saved_pd_in.take().filter(|&v| v > 0).or((max_pd > 0).then_some(max_pd)) {
                actions.push(ZenScreenAction::SetPdIn(restore));
            }
        }
    }

    // 3. Balanced Laptop Battery: scale PD-In based on host laptop battery & AC state.
    if cfg.balanced_laptop_battery && !rt.optimized_paused_charging && !pd_in_caps.is_empty() {
        let desired = if host.on_ac {
            max_pd
        } else if let Some(lp) = host.battery_percent {
            if lp <= 30 {
                if mon_battery.is_some() { 0 } else { mid_pd }
            } else if lp <= 50 && mon_battery.is_some() {
                mid_pd
            } else {
                max_pd
            }
        } else {
            max_pd
        };
        if pd_in_current != Some(desired) {
            actions.push(ZenScreenAction::SetPdIn(desired));
        }
    }

    // 4. Stop PD-Out below configurable monitor battery threshold.
    if cfg.stop_pd_out
        && let Some(batt) = mon_battery
    {
        let thresh = u16::from(cfg.stop_pd_out_threshold.clamp(10, 60));
        if batt <= thresh && !rt.pd_out_stopped {
            rt.pd_out_stopped = true;
            actions.push(ZenScreenAction::SetPdOut(0));
        } else if batt > thresh + 5 && rt.pd_out_stopped {
            rt.pd_out_stopped = false;
        }
    }

    actions
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn battery_and_optimized_charging_rules() {
        let cfg = ZenScreenConfig {
            battery_mode: true,
            battery_threshold: 25,
            optimized_charging: true,
            balanced_laptop_battery: false,
            stop_pd_out: true,
            stop_pd_out_threshold: 20,
            auto_dim: false,
            reduce_refresh_on_battery: false,
        };
        let mut rt = ZenScreenRuntime::default();
        let host = HostPowerStatus { on_ac: true, battery_percent: Some(90) };
        let caps = [0x0100, 0x0500, 0x0F00];

        // Discharging at 20% triggers brightness cap to 50 and stop PD-out.
        let acts = evaluate_battery_step(&cfg, &mut rt, Some(20), Some(0), &caps, Some(80), host);
        assert!(acts.contains(&ZenScreenAction::SetBrightness(50)));
        assert!(acts.contains(&ZenScreenAction::SetPdOut(0)));

        // Charging to 82% exits battery-mode dim (restoring 80) and pauses PD-in via min step -> 0.
        let acts = evaluate_battery_step(&cfg, &mut rt, Some(82), Some(0x0F00), &caps, Some(50), host);
        assert_eq!(acts, vec![ZenScreenAction::SetBrightness(80), ZenScreenAction::SetPdIn(0x0100), ZenScreenAction::SetPdIn(0)]);

        // Dropping to 68% resumes saved PD-in.
        let acts = evaluate_battery_step(&cfg, &mut rt, Some(68), Some(0), &caps, Some(80), host);
        assert!(acts.contains(&ZenScreenAction::SetPdIn(0x0F00)));
    }

    #[test]
    fn balanced_laptop_tiers() {
        let cfg = ZenScreenConfig { balanced_laptop_battery: true, ..Default::default() };
        let caps = [0x0100, 0x0500, 0x0F00];
        let mut rt = ZenScreenRuntime::default();

        // Laptop on battery <= 30% with ZenScreen battery -> stops PD-in (0).
        let acts = evaluate_battery_step(
            &cfg,
            &mut rt,
            Some(80),
            Some(0x0F00),
            &caps,
            Some(70),
            HostPowerStatus { on_ac: false, battery_percent: Some(25) },
        );
        assert_eq!(acts, vec![ZenScreenAction::SetPdIn(0)]);

        // Laptop 45% -> medium 5W PD-in (0x0500).
        let acts = evaluate_battery_step(
            &cfg,
            &mut rt,
            Some(80),
            Some(0),
            &caps,
            Some(70),
            HostPowerStatus { on_ac: false, battery_percent: Some(45) },
        );
        assert_eq!(acts, vec![ZenScreenAction::SetPdIn(0x0500)]);
    }
}
