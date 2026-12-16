//! Time-of-day brightness and profile scheduling.

use serde::{Deserialize, Serialize};
use crate::{platform::{load_json, save_json}, protocol::Result};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct ScheduleEntry {
    pub id: String, pub name: String, pub hour: u8, pub minute: u8,
    #[serde(default)] pub target_brightness: Option<u16>, #[serde(default)] pub target_profile: Option<String>, pub enabled: bool,
}

impl ScheduleEntry {
    pub fn minutes_of_day(&self) -> u16 { u16::from(self.hour.min(23)) * 60 + u16::from(self.minute.min(59)) }
    pub fn time_label(&self) -> String { format!("{:02}:{:02}", self.hour.min(23), self.minute.min(59)) }
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq, Default)]
pub struct ScheduleConfig { pub enabled: bool, #[serde(default)] pub target_monitor: Option<String>, pub entries: Vec<ScheduleEntry> }

pub fn load_schedule_config() -> ScheduleConfig { load_json("schedule.json") }
pub fn save_schedule_config(cfg: &ScheduleConfig) -> Result<()> { save_json("schedule.json", cfg) }

/// Parses `HH:MM` (24-hour clock, pure ASCII digits only).
pub fn parse_time(input: &str) -> Option<(u8, u8)> {
    let (h, m) = input.trim().split_once(':')?;
    let (h, m) = (h.trim(), m.trim());
    if h.is_empty() || m.is_empty() || !h.bytes().chain(m.bytes()).all(|b| b.is_ascii_digit()) { return None; }
    let (hour, minute): (u8, u8) = (h.parse().ok()?, m.parse().ok()?);
    (hour < 24 && minute < 60).then_some((hour, minute))
}

/// Returns the enabled entry in effect at `(hour, minute)` in a single zero-allocation pass.
pub fn active_entry(config: &ScheduleConfig, hour: u8, minute: u8) -> Option<&ScheduleEntry> {
    if !config.enabled { return None; }
    let now = u16::from(hour.min(23)) * 60 + u16::from(minute.min(59));
    let (le, any) = config.entries.iter().filter(|e| e.enabled).fold((None, None), |(mut le, mut any), e| {
        let t = e.minutes_of_day();
        if t <= now && le.is_none_or(|(bt, _)| t >= bt) { le = Some((t, e)); }
        if any.is_none_or(|(bt, _)| t >= bt) { any = Some((t, e)); }
        (le, any)
    });
    le.or(any).map(|(_, e)| e)
}

#[cfg(windows)]
pub fn local_time_hm() -> (u8, u8) {
    let mut st: windows_sys::Win32::Foundation::SYSTEMTIME = unsafe { std::mem::zeroed() };
    unsafe { windows_sys::Win32::System::SystemInformation::GetLocalTime(&mut st) };
    (st.wHour as u8, st.wMinute as u8)
}

#[cfg(target_os = "linux")]
pub fn local_time_hm() -> (u8, u8) {
    unsafe {
        let (now, mut tm) = (libc::time(std::ptr::null_mut()), std::mem::zeroed::<libc::tm>());
        if libc::localtime_r(&now, &mut tm).is_null() { (0, 0) } else { (tm.tm_hour.clamp(0, 23) as u8, tm.tm_min.clamp(0, 59) as u8) }
    }
}
