use std::fs;

use serde::{Deserialize, Serialize};

fn default_sleep_multiplier() -> f64 {
    1.0
}

fn default_idle_dim_level() -> u16 {
    5
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct GuiSettings {
    #[serde(default)]
    pub sync_brightness: bool,
    #[serde(default)]
    pub auto_rotate: bool,
    #[serde(default = "default_sleep_multiplier")]
    pub sleep_multiplier: f64,
    #[serde(default)]
    pub hotkeys_enabled: bool,
    /// Dim monitors via DDC/CI after this many minutes of inactivity (0 = disabled).
    #[serde(default)]
    pub idle_dim_minutes: u16,
    #[serde(default = "default_idle_dim_level")]
    pub idle_dim_level: u16,
}

impl Default for GuiSettings {
    fn default() -> Self {
        Self {
            sync_brightness: false,
            auto_rotate: false,
            sleep_multiplier: 1.0,
            hotkeys_enabled: false,
            idle_dim_minutes: 0,
            idle_dim_level: default_idle_dim_level(),
        }
    }
}

pub fn load() -> GuiSettings {
    let path = asusdisplay::config_dir().join("settings.json");
    let Ok(text) = fs::read_to_string(path) else {
        return GuiSettings::default();
    };
    let mut cfg: GuiSettings = serde_json::from_str(&text).unwrap_or_default();
    if !cfg.sleep_multiplier.is_finite() || cfg.sleep_multiplier <= 0.0 {
        cfg.sleep_multiplier = 1.0;
    }
    cfg
}

pub fn save(cfg: &GuiSettings) -> Result<(), String> {
    let path = asusdisplay::config_dir().join("settings.json");
    let json = serde_json::to_string_pretty(cfg).map_err(|e| e.to_string())?;
    fs::write(&path, json).map_err(|e| format!("{}: {e}", path.display()))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn settings_json_round_trip() {
        let cfg = GuiSettings {
            sync_brightness: true,
            auto_rotate: false,
            sleep_multiplier: 2.0,
            hotkeys_enabled: true,
            idle_dim_minutes: 10,
            idle_dim_level: 5,
        };
        let json = serde_json::to_string(&cfg).unwrap();
        let parsed: GuiSettings = serde_json::from_str(&json).unwrap();
        assert_eq!(parsed, cfg);

        let empty: GuiSettings = serde_json::from_str("{}").unwrap();
        assert_eq!(empty, GuiSettings::default());
    }
}
