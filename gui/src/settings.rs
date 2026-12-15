use std::fs;

use serde::{Deserialize, Serialize};

use crate::i18n::UiLanguage;
use crate::theme::AppTheme;

fn default_sleep_multiplier() -> f64 {
    1.0
}

fn default_idle_dim_level() -> u16 {
    5
}

fn default_appsync_poll_ms() -> u64 {
    2000
}

fn default_auto_check_updates() -> bool {
    true
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct GuiSettings {
    #[serde(default)]
    pub sync_brightness: bool,
    #[serde(default)]
    pub mode_sync: bool,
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
    #[serde(default)]
    pub target_mode: bool,
    #[serde(default)]
    pub auto_sync_hdr: bool,
    #[serde(default)]
    pub theme: AppTheme,
    #[serde(default)]
    pub ui_language: UiLanguage,
    #[serde(default)]
    pub sync_osd_language: bool,
    #[serde(default = "default_appsync_poll_ms")]
    pub appsync_poll_ms: u64,
    #[serde(default = "default_auto_check_updates")]
    pub auto_check_updates: bool,
}

impl Default for GuiSettings {
    fn default() -> Self {
        Self {
            sync_brightness: false,
            mode_sync: false,
            auto_rotate: false,
            sleep_multiplier: 1.0,
            hotkeys_enabled: false,
            idle_dim_minutes: 0,
            idle_dim_level: default_idle_dim_level(),
            target_mode: false,
            auto_sync_hdr: false,
            theme: AppTheme::default(),
            ui_language: UiLanguage::default(),
            sync_osd_language: false,
            appsync_poll_ms: default_appsync_poll_ms(),
            auto_check_updates: default_auto_check_updates(),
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
    cfg.appsync_poll_ms = cfg.appsync_poll_ms.clamp(500, 60_000);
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
            mode_sync: true,
            auto_rotate: false,
            sleep_multiplier: 2.0,
            hotkeys_enabled: true,
            idle_dim_minutes: 10,
            idle_dim_level: 5,
            target_mode: true,
            auto_sync_hdr: true,
            theme: AppTheme::Rog,
            ui_language: UiLanguage::Ja,
            sync_osd_language: true,
            appsync_poll_ms: 1500,
            auto_check_updates: false,
        };
        let json = serde_json::to_string(&cfg).unwrap();
        let parsed: GuiSettings = serde_json::from_str(&json).unwrap();
        assert_eq!(parsed, cfg);

        let empty: GuiSettings = serde_json::from_str("{}").unwrap();
        assert_eq!(empty, GuiSettings::default());
    }
}
