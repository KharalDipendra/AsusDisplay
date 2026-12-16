//! Customizable hotkey definitions, normalization, and conflict detection (`hotkeys.json`).

use std::{collections::HashSet, fs};
use serde::{Deserialize, Serialize};
use crate::{platform::{config_dir, save_json}, protocol::Result};

macro_rules! define_hotkeys {
    ($( $v:ident => ($label:literal, $en:expr, $c:expr, $a:expr, $s:expr, $k:literal) ),+ $(,)?) => {
        #[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
        #[serde(rename_all = "kebab-case")]
        pub enum HotkeyAction { $( $v, )+ }
        impl HotkeyAction {
            pub const ALL: [Self; 21] = [$( Self::$v ),+];
            pub fn label(self) -> &'static str { match self { $( Self::$v => $label, )+ } }
        }
        pub fn default_bindings() -> Vec<HotkeyBinding> {
            vec![$( HotkeyBinding { action: HotkeyAction::$v, enabled: $en, combo: KeyCombo::new($c, $a, $s, $k) } ),+]
        }
    };
}

define_hotkeys! {
    EzOsdToggle       => ("EZ OSD Menu (Open / Cycle)", true,  true, true, false, "0"),
    BrightnessUp      => ("Brightness +5",              true,  true, true, false, "Up"),
    BrightnessDown    => ("Brightness -5",              true,  true, true, false, "Down"),
    ToggleCrosshair   => ("Toggle Crosshair",           true,  true, true, false, "C"),
    CycleFpsCounter   => ("Cycle FPS Counter",          true,  true, true, false, "F"),
    CycleInput        => ("Cycle Input Source",         true,  true, true, false, "K"),
    ContrastUp        => ("Contrast +5",                false, true, true, false, "PageUp"),
    ContrastDown      => ("Contrast -5",                false, true, true, false, "PageDown"),
    SaturationUp      => ("Saturation +5",              false, true, true, false, "S"),
    SaturationDown    => ("Saturation -5",              false, true, true, true,  "S"),
    OverdriveUp       => ("OverDrive +1",               false, true, true, false, "O"),
    OverdriveDown     => ("OverDrive -1",               false, true, true, true,  "O"),
    BlueLightUp       => ("Blue Light Filter +1",       false, true, true, false, "B"),
    BlueLightDown     => ("Blue Light Filter -1",       false, true, true, true,  "B"),
    ShadowBoostUp     => ("Shadow Boost +1",            false, true, true, false, "H"),
    ShadowBoostDown   => ("Shadow Boost -1",            false, true, true, true,  "H"),
    ToggleAscr        => ("Toggle ASCR",                false, true, true, false, "A"),
    TogglePipPbp      => ("Toggle PIP / PBP",           false, true, true, false, "P"),
    ToggleKvm         => ("Toggle Smart KVM",           false, true, true, false, "M"),
    SwitchKvmUsb      => ("Switch KVM USB-B / USB-C",   false, true, true, false, "U"),
    TogglePowerSaving => ("Toggle Power Saving",        false, true, true, false, "E"),
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct KeyCombo { pub ctrl: bool, pub alt: bool, pub shift: bool, pub key: String }

impl KeyCombo {
    pub fn new(ctrl: bool, alt: bool, shift: bool, key: &str) -> Self { Self { ctrl, alt, shift, key: normalize_key(key) } }
    pub fn format_label(&self) -> String {
        if self.key.is_empty() { return "Unassigned".into(); }
        let mut p = Vec::with_capacity(4);
        if self.ctrl { p.push("Ctrl"); }
        if self.alt { p.push("Alt"); }
        if self.shift { p.push("Shift"); }
        p.push(&self.key);
        p.join("+")
    }
    pub fn is_valid(&self) -> bool { (self.ctrl || self.alt || self.shift) && !self.key.is_empty() }
}

pub fn normalize_key(k: &str) -> String {
    match k.trim().to_ascii_lowercase().as_str() {
        "up" | "arrowup" => "Up".into(), "down" | "arrowdown" => "Down".into(),
        "left" | "arrowleft" => "Left".into(), "right" | "arrowright" => "Right".into(),
        "pageup" | "prior" => "PageUp".into(), "pagedown" | "next" => "PageDown".into(),
        "enter" | "return" => "Enter".into(), "backspace" | "back" => "Backspace".into(),
        "space" => "Space".into(), "tab" => "Tab".into(),
        s if s.len() == 1 => s.to_ascii_uppercase(),
        s @ ("f1" | "f2" | "f3" | "f4" | "f5" | "f6" | "f7" | "f8" | "f9" | "f10" | "f11" | "f12") => s.to_ascii_uppercase(),
        other => other.into(),
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct HotkeyBinding { pub action: HotkeyAction, pub enabled: bool, pub combo: KeyCombo }

fn default_true() -> bool { true }

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct HotkeyConfig {
    #[serde(default)] pub enabled: bool, #[serde(default = "default_true")] pub target_under_cursor: bool,
    #[serde(default = "default_true")] pub ez_osd_nav_enabled: bool, #[serde(default)] pub gamepad_osd_enabled: bool,
    #[serde(default = "default_bindings")] pub bindings: Vec<HotkeyBinding>,
}

impl Default for HotkeyConfig {
    fn default() -> Self { Self { enabled: false, target_under_cursor: true, ez_osd_nav_enabled: true, gamepad_osd_enabled: false, bindings: default_bindings() } }
}

impl HotkeyConfig {
    pub fn find_conflict(&self, action: HotkeyAction, combo: &KeyCombo) -> Option<HotkeyAction> {
        let key = normalize_key(&combo.key);
        if !(combo.ctrl || combo.alt || combo.shift) || key.is_empty() { return None; }
        self.bindings.iter().find(|b| b.action != action && b.enabled && (b.combo.ctrl, b.combo.alt, b.combo.shift) == (combo.ctrl, combo.alt, combo.shift) && normalize_key(&b.combo.key) == key).map(|b| b.action)
    }
    pub fn ensure_all_actions(&mut self) {
        let mut seen = HashSet::with_capacity(HotkeyAction::ALL.len());
        self.bindings.retain_mut(|b| { b.combo.key = normalize_key(&b.combo.key); seen.insert(b.action) });
        for def in default_bindings() { if seen.insert(def.action) { self.bindings.push(def); } }
    }
}

pub fn load_config(fallback_enabled: bool) -> HotkeyConfig {
    let mut cfg: HotkeyConfig = fs::read_to_string(config_dir().join("hotkeys.json")).ok().and_then(|t| serde_json::from_str(&t).ok())
        .unwrap_or_else(|| HotkeyConfig { enabled: fallback_enabled, ..Default::default() });
    cfg.ensure_all_actions();
    cfg
}

pub fn save_config(cfg: &HotkeyConfig) -> Result<()> { save_json("hotkeys.json", cfg) }
