//! Customizable hotkey definitions & conflict detection (`HotKeyPage` / `HotKeyGroup` / `hotkey.json`).

use std::fs;
use std::path::PathBuf;

use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum HotkeyAction {
    EzOsdToggle,
    BrightnessUp,
    BrightnessDown,
    ContrastUp,
    ContrastDown,
    SaturationUp,
    SaturationDown,
    OverdriveUp,
    OverdriveDown,
    BlueLightUp,
    BlueLightDown,
    ShadowBoostUp,
    ShadowBoostDown,
    ToggleAscr,
    TogglePipPbp,
    ToggleKvm,
    SwitchKvmUsb,
    TogglePowerSaving,
    ToggleCrosshair,
    CycleFpsCounter,
    CycleInput,
}

impl HotkeyAction {
    pub const ALL: [Self; 21] = [
        Self::EzOsdToggle,
        Self::BrightnessUp,
        Self::BrightnessDown,
        Self::ContrastUp,
        Self::ContrastDown,
        Self::SaturationUp,
        Self::SaturationDown,
        Self::OverdriveUp,
        Self::OverdriveDown,
        Self::BlueLightUp,
        Self::BlueLightDown,
        Self::ShadowBoostUp,
        Self::ShadowBoostDown,
        Self::ToggleAscr,
        Self::TogglePipPbp,
        Self::ToggleKvm,
        Self::SwitchKvmUsb,
        Self::TogglePowerSaving,
        Self::ToggleCrosshair,
        Self::CycleFpsCounter,
        Self::CycleInput,
    ];

    pub fn label(self) -> &'static str {
        match self {
            Self::EzOsdToggle => "EZ OSD Menu (Open / Cycle)",
            Self::BrightnessUp => "Brightness +5",
            Self::BrightnessDown => "Brightness -5",
            Self::ContrastUp => "Contrast +5",
            Self::ContrastDown => "Contrast -5",
            Self::SaturationUp => "Saturation +5",
            Self::SaturationDown => "Saturation -5",
            Self::OverdriveUp => "OverDrive +1",
            Self::OverdriveDown => "OverDrive -1",
            Self::BlueLightUp => "Blue Light Filter +1",
            Self::BlueLightDown => "Blue Light Filter -1",
            Self::ShadowBoostUp => "Shadow Boost +1",
            Self::ShadowBoostDown => "Shadow Boost -1",
            Self::ToggleAscr => "Toggle ASCR",
            Self::TogglePipPbp => "Toggle PIP / PBP",
            Self::ToggleKvm => "Toggle Smart KVM",
            Self::SwitchKvmUsb => "Switch KVM USB-B / USB-C",
            Self::TogglePowerSaving => "Toggle Power Saving",
            Self::ToggleCrosshair => "Toggle Crosshair",
            Self::CycleFpsCounter => "Cycle FPS Counter",
            Self::CycleInput => "Cycle Input Source",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct KeyCombo {
    pub ctrl: bool,
    pub alt: bool,
    pub shift: bool,
    pub key: String,
}

impl KeyCombo {
    pub fn new(ctrl: bool, alt: bool, shift: bool, key: &str) -> Self {
        Self {
            ctrl,
            alt,
            shift,
            key: normalize_key(key),
        }
    }

    pub fn format_label(&self) -> String {
        if self.key.is_empty() {
            return "Unassigned".into();
        }
        let mut parts = Vec::new();
        if self.ctrl { parts.push("Ctrl"); }
        if self.alt { parts.push("Alt"); }
        if self.shift { parts.push("Shift"); }
        parts.push(&self.key);
        parts.join("+")
    }

    pub fn is_valid(&self) -> bool {
        (self.ctrl || self.alt || self.shift) && !self.key.is_empty()
    }
}

pub fn normalize_key(k: &str) -> String {
    match k.trim().to_ascii_lowercase().as_str() {
        "up" | "arrowup" => "Up".into(),
        "down" | "arrowdown" => "Down".into(),
        "left" | "arrowleft" => "Left".into(),
        "right" | "arrowright" => "Right".into(),
        "enter" | "return" => "Enter".into(),
        "backspace" | "back" => "Backspace".into(),
        "space" => "Space".into(),
        "tab" => "Tab".into(),
        s if s.len() == 1 => s.to_ascii_uppercase(),
        s if s.starts_with('f') && s[1..].parse::<u8>().is_ok_and(|n| (1..=12).contains(&n)) => {
            s.to_ascii_uppercase()
        }
        other => other.to_string(),
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct HotkeyBinding {
    pub action: HotkeyAction,
    pub enabled: bool,
    pub combo: KeyCombo,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct HotkeyConfig {
    #[serde(default)]
    pub enabled: bool,
    #[serde(default = "default_true")]
    pub target_under_cursor: bool,
    #[serde(default = "default_true")]
    pub ez_osd_nav_enabled: bool,
    #[serde(default)]
    pub gamepad_osd_enabled: bool,
    #[serde(default = "default_bindings")]
    pub bindings: Vec<HotkeyBinding>,
}

fn default_true() -> bool {
    true
}

pub fn default_bindings() -> Vec<HotkeyBinding> {
    vec![
        HotkeyBinding { action: HotkeyAction::EzOsdToggle, enabled: true, combo: KeyCombo::new(true, true, false, "0") },
        HotkeyBinding { action: HotkeyAction::BrightnessUp, enabled: true, combo: KeyCombo::new(true, true, false, "Up") },
        HotkeyBinding { action: HotkeyAction::BrightnessDown, enabled: true, combo: KeyCombo::new(true, true, false, "Down") },
        HotkeyBinding { action: HotkeyAction::ToggleCrosshair, enabled: true, combo: KeyCombo::new(true, true, false, "C") },
        HotkeyBinding { action: HotkeyAction::CycleFpsCounter, enabled: true, combo: KeyCombo::new(true, true, false, "F") },
        HotkeyBinding { action: HotkeyAction::CycleInput, enabled: true, combo: KeyCombo::new(true, true, false, "K") },
        HotkeyBinding { action: HotkeyAction::ContrastUp, enabled: false, combo: KeyCombo::new(true, true, false, "PageUp") },
        HotkeyBinding { action: HotkeyAction::ContrastDown, enabled: false, combo: KeyCombo::new(true, true, false, "PageDown") },
        HotkeyBinding { action: HotkeyAction::SaturationUp, enabled: false, combo: KeyCombo::new(true, true, false, "S") },
        HotkeyBinding { action: HotkeyAction::SaturationDown, enabled: false, combo: KeyCombo::new(true, true, true, "S") },
        HotkeyBinding { action: HotkeyAction::OverdriveUp, enabled: false, combo: KeyCombo::new(true, true, false, "O") },
        HotkeyBinding { action: HotkeyAction::OverdriveDown, enabled: false, combo: KeyCombo::new(true, true, true, "O") },
        HotkeyBinding { action: HotkeyAction::BlueLightUp, enabled: false, combo: KeyCombo::new(true, true, false, "B") },
        HotkeyBinding { action: HotkeyAction::BlueLightDown, enabled: false, combo: KeyCombo::new(true, true, true, "B") },
        HotkeyBinding { action: HotkeyAction::ShadowBoostUp, enabled: false, combo: KeyCombo::new(true, true, false, "H") },
        HotkeyBinding { action: HotkeyAction::ShadowBoostDown, enabled: false, combo: KeyCombo::new(true, true, true, "H") },
        HotkeyBinding { action: HotkeyAction::ToggleAscr, enabled: false, combo: KeyCombo::new(true, true, false, "A") },
        HotkeyBinding { action: HotkeyAction::TogglePipPbp, enabled: false, combo: KeyCombo::new(true, true, false, "P") },
        HotkeyBinding { action: HotkeyAction::ToggleKvm, enabled: false, combo: KeyCombo::new(true, true, false, "M") },
        HotkeyBinding { action: HotkeyAction::SwitchKvmUsb, enabled: false, combo: KeyCombo::new(true, true, false, "U") },
        HotkeyBinding { action: HotkeyAction::TogglePowerSaving, enabled: false, combo: KeyCombo::new(true, true, false, "E") },
    ]
}

impl Default for HotkeyConfig {
    fn default() -> Self {
        Self {
            enabled: false,
            target_under_cursor: true,
            ez_osd_nav_enabled: true,
            gamepad_osd_enabled: false,
            bindings: default_bindings(),
        }
    }
}

impl HotkeyConfig {
    pub fn find_conflict(&self, action: HotkeyAction, combo: &KeyCombo) -> Option<HotkeyAction> {
        if !combo.is_valid() {
            return None;
        }
        self.bindings
            .iter()
            .find(|b| b.action != action && b.enabled && b.combo == *combo)
            .map(|b| b.action)
    }

    pub fn ensure_all_actions(&mut self) {
        for def in default_bindings() {
            if !self.bindings.iter().any(|b| b.action == def.action) {
                self.bindings.push(def);
            }
        }
    }
}

fn config_path() -> PathBuf {
    crate::config_dir().join("hotkeys.json")
}

pub fn load_config(fallback_enabled: bool) -> HotkeyConfig {
    let mut cfg: HotkeyConfig = fs::read_to_string(config_path())
        .ok()
        .and_then(|t| serde_json::from_str(&t).ok())
        .unwrap_or_else(|| HotkeyConfig {
            enabled: fallback_enabled,
            ..Default::default()
        });
    cfg.ensure_all_actions();
    cfg
}

pub fn save_config(cfg: &HotkeyConfig) -> crate::Result<()> {
    let path = config_path();
    let json = serde_json::to_string_pretty(cfg).map_err(|e| e.to_string())?;
    fs::write(&path, json).map_err(|e| format!("{}: {e}", path.display()))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn conflicts_and_formatting() {
        let mut cfg = HotkeyConfig::default();
        assert_eq!(cfg.find_conflict(HotkeyAction::ContrastUp, &KeyCombo::new(true, true, false, "Up")), Some(HotkeyAction::BrightnessUp));
        assert!(cfg.find_conflict(HotkeyAction::BrightnessUp, &KeyCombo::new(true, true, false, "Up")).is_none());
        cfg.bindings.pop();
        assert!(cfg.bindings.len() < HotkeyAction::ALL.len());
        cfg.ensure_all_actions();
        assert_eq!(cfg.bindings.len(), HotkeyAction::ALL.len());
        assert_eq!(KeyCombo::new(true, true, false, "arrowup").format_label(), "Ctrl+Alt+Up");
    }
}
