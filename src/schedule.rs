use std::fs;

use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct ScheduleEntry {
    pub id: String,
    pub name: String,
    pub hour: u8,
    pub minute: u8,
    #[serde(default)]
    pub target_brightness: Option<u16>,
    #[serde(default)]
    pub target_profile: Option<String>,
    pub enabled: bool,
}

impl ScheduleEntry {
    pub fn minutes_of_day(&self) -> u16 {
        u16::from(self.hour.min(23)) * 60 + u16::from(self.minute.min(59))
    }

    pub fn time_label(&self) -> String {
        format!("{:02}:{:02}", self.hour.min(23), self.minute.min(59))
    }
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq, Default)]
pub struct ScheduleConfig {
    pub enabled: bool,
    /// `None` or `Some("all")` applies to every monitor; otherwise a monitor model name.
    #[serde(default)]
    pub target_monitor: Option<String>,
    pub entries: Vec<ScheduleEntry>,
}

pub fn load_schedule_config() -> ScheduleConfig {
    let path = crate::config_dir().join("schedule.json");
    let Ok(text) = fs::read_to_string(path) else {
        return ScheduleConfig::default();
    };
    serde_json::from_str(&text).unwrap_or_default()
}

pub fn save_schedule_config(cfg: &ScheduleConfig) -> Result<(), String> {
    let path = crate::config_dir().join("schedule.json");
    let json = serde_json::to_string_pretty(cfg).map_err(|e| e.to_string())?;
    fs::write(&path, json).map_err(|e| format!("{}: {e}", path.display()))
}

/// Parses `HH:MM` (24-hour clock, e.g. `"8:00"` or `"21:30"`).
pub fn parse_time(input: &str) -> Option<(u8, u8)> {
    let (h, m) = input.trim().split_once(':')?;
    let hour: u8 = h.trim().parse().ok()?;
    let minute: u8 = m.trim().parse().ok()?;
    (hour < 24 && minute < 60).then_some((hour, minute))
}

/// Returns the enabled entry currently in effect at `(hour, minute)` (24h local time),
/// wrapping around midnight to yesterday's latest entry.
pub fn active_entry(config: &ScheduleConfig, hour: u8, minute: u8) -> Option<&ScheduleEntry> {
    if !config.enabled {
        return None;
    }
    let now = u16::from(hour.min(23)) * 60 + u16::from(minute.min(59));
    let enabled: Vec<&ScheduleEntry> = config.entries.iter().filter(|e| e.enabled).collect();
    if enabled.is_empty() {
        return None;
    }

    enabled
        .iter()
        .copied()
        .filter(|e| e.minutes_of_day() <= now)
        .max_by_key(|e| e.minutes_of_day())
        .or_else(|| enabled.into_iter().max_by_key(|e| e.minutes_of_day()))
}

/// Current local wall-clock `(hour, minute)` in 24-hour format.
#[cfg(windows)]
pub fn local_time_hm() -> (u8, u8) {
    use std::mem::zeroed;
    use windows_sys::Win32::Foundation::SYSTEMTIME;
    use windows_sys::Win32::System::SystemInformation::GetLocalTime;

    // SAFETY: `st` is an out-pointer to a POD SYSTEMTIME struct.
    let mut st: SYSTEMTIME = unsafe { zeroed() };
    unsafe { GetLocalTime(&mut st) };
    (st.wHour as u8, st.wMinute as u8)
}

#[cfg(target_os = "linux")]
pub fn local_time_hm() -> (u8, u8) {
    use std::mem::zeroed;

    // SAFETY: `localtime_r` writes into our stack-allocated `tm` struct.
    unsafe {
        let now = libc::time(std::ptr::null_mut());
        let mut tm: libc::tm = zeroed();
        if libc::localtime_r(&now, &mut tm).is_null() {
            return (0, 0);
        }
        (tm.tm_hour.clamp(0, 23) as u8, tm.tm_min.clamp(0, 59) as u8)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn entry(id: &str, hour: u8, minute: u8, enabled: bool) -> ScheduleEntry {
        ScheduleEntry {
            id: id.into(),
            name: id.into(),
            hour,
            minute,
            target_brightness: Some(50),
            target_profile: None,
            enabled,
        }
    }

    #[test]
    fn parses_valid_times() {
        assert_eq!(parse_time("8:00"), Some((8, 0)));
        assert_eq!(parse_time("21:45"), Some((21, 45)));
        assert_eq!(parse_time("00:00"), Some((0, 0)));
        assert_eq!(parse_time("24:00"), None);
        assert_eq!(parse_time("12:60"), None);
        assert_eq!(parse_time("nope"), None);
    }

    #[test]
    fn picks_latest_entry_and_wraps_midnight() {
        let cfg = ScheduleConfig {
            enabled: true,
            target_monitor: None,
            entries: vec![
                entry("day", 8, 0, true),
                entry("evening", 18, 30, false),
                entry("night", 21, 0, true),
            ],
        };

        assert_eq!(active_entry(&cfg, 8, 0).map(|e| e.id.as_str()), Some("day"));
        assert_eq!(active_entry(&cfg, 19, 0).map(|e| e.id.as_str()), Some("day"));
        assert_eq!(active_entry(&cfg, 21, 0).map(|e| e.id.as_str()), Some("night"));
        assert_eq!(active_entry(&cfg, 1, 30).map(|e| e.id.as_str()), Some("night"));

        let disabled = ScheduleConfig { enabled: false, ..cfg };
        assert!(active_entry(&disabled, 12, 0).is_none());
    }
}
