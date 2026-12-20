//! Persisted GUI preferences stored in `settings.json` via `asusdisplay::platform`.
use asusdisplay::{platform::{load_json, save_json}, protocol::sanitize_sleep_multiplier};
use serde::{Deserialize, Serialize};
use crate::theme::{AppTheme, TextRendering, i18n::UiLanguage};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
#[serde(default)]
pub struct GuiSettings {
    pub sync_brightness: bool, pub mode_sync: bool, pub auto_rotate: bool, pub sleep_multiplier: f64,
    pub hotkeys_enabled: bool, pub idle_dim_minutes: u16, pub idle_dim_level: u16, pub target_mode: bool,
    pub theme: AppTheme, pub text_rendering: TextRendering, pub ui_language: UiLanguage, pub sync_osd_language: bool, pub appsync_poll_ms: u64, pub auto_check_updates: bool,
}
impl Default for GuiSettings {
    fn default() -> Self {
        Self { sync_brightness: false, mode_sync: false, auto_rotate: false, sleep_multiplier: 1.0, hotkeys_enabled: false, idle_dim_minutes: 0, idle_dim_level: 5, target_mode: false, theme: AppTheme::default(), text_rendering: TextRendering::default(), ui_language: UiLanguage::default(), sync_osd_language: false, appsync_poll_ms: 2000, auto_check_updates: true }
    }
}
pub fn load() -> GuiSettings {
    let mut c: GuiSettings = load_json("settings.json");
    c.sleep_multiplier = sanitize_sleep_multiplier(c.sleep_multiplier);
    (c.appsync_poll_ms, c.idle_dim_level) = (c.appsync_poll_ms.clamp(500, 60_000), c.idle_dim_level.min(100));
    c
}
pub fn save(cfg: &GuiSettings) -> Result<(), String> { save_json("settings.json", cfg) }

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn settings_json_round_trip_and_sanitization() {
        let cfg = GuiSettings { sync_brightness: true, mode_sync: true, sleep_multiplier: 2.0, hotkeys_enabled: true, idle_dim_minutes: 10, target_mode: true, theme: AppTheme::RosePineLight, text_rendering: TextRendering::Subpixel, ui_language: UiLanguage::Ja, sync_osd_language: true, appsync_poll_ms: 1500, auto_check_updates: false, ..Default::default() };
        assert_eq!(serde_json::from_str::<GuiSettings>(&serde_json::to_string(&cfg).unwrap()).unwrap(), cfg);
        assert_eq!(serde_json::from_str::<GuiSettings>("{}").unwrap(), GuiSettings::default());
        assert_eq!(sanitize_sleep_multiplier(serde_json::from_str::<GuiSettings>(r#"{"auto_sync_hdr":true,"sleep_multiplier":-5.0}"#).unwrap().sleep_multiplier), 1.0);
    }
}
