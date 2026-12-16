//! ZenScreen portable monitor battery & USB-PD power automation (`ZenScreenPowerSavingManager.cs`).

use std::collections::HashMap;

use serde::{Deserialize, Serialize};

use crate::platform::{load_json, save_json};
use crate::protocol::Result;

fn default_threshold() -> u8 { 20 }

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ZenScreenConfig {
    #[serde(default)] pub battery_mode: bool,
    #[serde(default = "default_threshold")] pub battery_threshold: u8,
    #[serde(default)] pub optimized_charging: bool,
    #[serde(default)] pub balanced_laptop_battery: bool,
    #[serde(default)] pub stop_pd_out: bool,
    #[serde(default = "default_threshold")] pub stop_pd_out_threshold: u8,
    #[serde(default)] pub auto_dim: bool,
    #[serde(default)] pub reduce_refresh_on_battery: bool,
}

impl Default for ZenScreenConfig {
    fn default() -> Self {
        Self { battery_mode: false, battery_threshold: 20, optimized_charging: false, balanced_laptop_battery: false, stop_pd_out: false, stop_pd_out_threshold: 20, auto_dim: false, reduce_refresh_on_battery: false }
    }
}

pub fn load_config() -> ZenScreenConfig { load_json("zenscreen.json") }
pub fn save_config(cfg: &ZenScreenConfig) -> Result<()> { save_json("zenscreen.json", cfg) }

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct HostPowerStatus { pub on_ac: bool, pub battery_percent: Option<u8> }

pub fn host_power_status() -> HostPowerStatus {
    #[cfg(windows)]
    {
        use std::mem::zeroed;
        use windows_sys::Win32::System::Power::{GetSystemPowerStatus, SYSTEM_POWER_STATUS};
        let mut st: SYSTEM_POWER_STATUS = unsafe { zeroed() };
        if unsafe { GetSystemPowerStatus(&mut st) } != 0 {
            return HostPowerStatus { on_ac: st.ACLineStatus == 1, battery_percent: (st.BatteryLifePercent <= 100).then_some(st.BatteryLifePercent) };
        }
    }
    #[cfg(target_os = "linux")]
    {
        use std::fs;
        if let Ok(entries) = fs::read_dir("/sys/class/power_supply") {
            let (mut seen_mains, mut any_mains_online, mut pct) = (false, false, None);
            for p in entries.flatten().map(|e| e.path()) {
                match fs::read_to_string(p.join("type")).unwrap_or_default().trim() {
                    "Mains" => if let Ok(o) = fs::read_to_string(p.join("online")) { seen_mains = true; any_mains_online |= o.trim() == "1"; }
                    "Battery" if pct.is_none() => pct = fs::read_to_string(p.join("capacity")).ok().and_then(|s| s.trim().parse::<u8>().ok()).map(|v| v.min(100)),
                    _ => {}
                }
            }
            if pct.is_some() || seen_mains { return HostPowerStatus { on_ac: !seen_mains || any_mains_online, battery_percent: pct }; }
        }
    }
    HostPowerStatus { on_ac: true, battery_percent: None }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ZenScreenAction { SetBrightness(u16), SetPdIn(u16), SetPdOut(u16) }

#[derive(Debug, Default)]
pub struct ZenScreenRuntime {
    pub battery_mode_active: bool, pub saved_brightness: Option<u16>,
    pub optimized_paused_charging: bool, pub saved_pd_in: Option<u16>,
    pub pd_out_stopped: bool, pub auto_dimmed: bool, pub auto_dim_saved_brightness: Option<u16>,
}

#[derive(Debug, Default)]
pub struct ZenScreenController { per_monitor: HashMap<String, ZenScreenRuntime> }
impl ZenScreenController { pub fn runtime_mut(&mut self, id: &str) -> &mut ZenScreenRuntime { self.per_monitor.entry(id.to_string()).or_default() } }

/// Pure hysteresis decision function: restores & clears latches on disable and tracks `effective_pd_in`.
pub fn evaluate_battery_step(
    cfg: &ZenScreenConfig, rt: &mut ZenScreenRuntime, mon_battery: Option<u16>,
    pd_in_current: Option<u16>, pd_in_caps: &[u16], cur_brightness: Option<u16>, host: HostPowerStatus,
) -> Vec<ZenScreenAction> {
    let mut actions = Vec::new();
    let (min_pd, max_pd) = (pd_in_caps.iter().copied().filter(|&v| v >= 0x0100).min().unwrap_or(0), pd_in_caps.iter().copied().max().unwrap_or(0));
    let (mid_pd, mut eff_pd) = (pd_in_caps.iter().copied().filter(|&v| v >= 0x0500).min().unwrap_or(min_pd), pd_in_current);

    let cap_now = cfg.battery_mode && mon_battery.is_some_and(|b| pd_in_current.unwrap_or(0) == 0 && b <= u16::from(cfg.battery_threshold.clamp(10, 60)));
    if cap_now && !rt.battery_mode_active {
        rt.battery_mode_active = true;
        if let Some(b) = cur_brightness.filter(|&b| b > 50) { rt.saved_brightness = Some(b); actions.push(ZenScreenAction::SetBrightness(50)); }
    } else if !cap_now && rt.battery_mode_active && (!cfg.battery_mode || mon_battery.is_some()) {
        rt.battery_mode_active = false;
        if let Some(prev) = rt.saved_brightness.take() { actions.push(ZenScreenAction::SetBrightness(prev)); }
    }

    let balanced_active = cfg.balanced_laptop_battery && !pd_in_caps.is_empty();
    if rt.optimized_paused_charging && (!cfg.optimized_charging || mon_battery.is_some_and(|b| b <= 70)) {
        rt.optimized_paused_charging = false;
        let restore = rt.saved_pd_in.take().filter(|&v| v > 0).or((max_pd > 0).then_some(max_pd));
        if !balanced_active && let Some(v) = restore && eff_pd != Some(v) { actions.push(ZenScreenAction::SetPdIn(v)); eff_pd = Some(v); }
    } else if cfg.optimized_charging && !rt.optimized_paused_charging && mon_battery.is_some_and(|b| b >= 81) {
        rt.optimized_paused_charging = true;
        if rt.saved_pd_in.is_none() { rt.saved_pd_in = pd_in_current; }
        if eff_pd != Some(0) {
            if min_pd > 0 && eff_pd != Some(min_pd) { actions.push(ZenScreenAction::SetPdIn(min_pd)); }
            actions.push(ZenScreenAction::SetPdIn(0));
            eff_pd = Some(0);
        }
    }

    if balanced_active && !rt.optimized_paused_charging {
        let desired = match (host.on_ac, host.battery_percent) {
            (false, Some(lp)) if lp <= 30 => if mon_battery.is_some() { 0 } else { mid_pd },
            (false, Some(lp)) if lp <= 50 && mon_battery.is_some() => mid_pd,
            _ => max_pd,
        };
        if eff_pd != Some(desired) { actions.push(ZenScreenAction::SetPdIn(desired)); }
    }

    if cfg.stop_pd_out && let Some(batt) = mon_battery {
        let th = u16::from(cfg.stop_pd_out_threshold.clamp(10, 60));
        if batt <= th && !rt.pd_out_stopped { rt.pd_out_stopped = true; actions.push(ZenScreenAction::SetPdOut(0)); }
        else if batt > th + 5 { rt.pd_out_stopped = false; }
    } else if !cfg.stop_pd_out { rt.pd_out_stopped = false; }
    actions
}
