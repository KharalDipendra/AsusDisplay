//! ASUS monitor light bar over USB HID (`0b05:1ac8`, `ScreenLightBarHid.dll`).

use std::collections::BTreeMap;
use std::ops::{Deref, DerefMut};
use std::time::Duration;

use serde::{Deserialize, Serialize};

use crate::platform::{load_json, save_json};
use crate::protocol::Result;
use crate::protocol::registry::{MonitorRegistry, UsbKind};
use crate::transport::hid::{self, HidDevice, HidFilter};

const REPORT_ID: u8 = 0xEC;
const REPORT_LEN: usize = 65;
/// What the control interface looks like. The USB ids come from the registry.
const HID_FILTER: HidFilter = HidFilter { vid: 0, pid: 0, usage_pages: &[], min_output_len: REPORT_LEN as u16, min_feature_len: 0 };

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Effect { Static = 1, Breath = 2, Strobe = 3, Cycle = 4, Rainbow = 5 }

impl Effect {
    pub fn parse(s: &str) -> Option<Self> {
        match s.trim().to_ascii_lowercase().as_str() {
            "static" => Some(Self::Static), "breath" | "breathing" => Some(Self::Breath), "strobe" | "strobing" => Some(Self::Strobe),
            "cycle" | "color-cycle" => Some(Self::Cycle), "rainbow" => Some(Self::Rainbow), _ => None,
        }
    }
    pub fn from_id(id: u8) -> Self { match id { 2 => Self::Breath, 3 => Self::Strobe, 4 => Self::Cycle, 5 => Self::Rainbow, _ => Self::Static } }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct LightBarZones { pub front_on: bool, pub brightness: u8, pub kelvin: u16, pub rgb_on: bool, pub effect: Effect, pub r: u8, pub g: u8, pub b: u8 }
impl Default for LightBarZones {
    fn default() -> Self { Self { front_on: false, brightness: 70, kelvin: 4600, rgb_on: false, effect: Effect::Static, r: 196, g: 167, b: 231 } }
}

#[derive(Debug, Clone, PartialEq, Eq, Default, Serialize, Deserialize)]
pub struct LightBarHwState { pub path: String, pub serial: Option<String>, pub model: Option<String>, pub firmware: Option<String>, pub overpower: bool, #[serde(flatten)] pub zones: LightBarZones }
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LightBarPreset { pub name: String, #[serde(flatten)] pub zones: LightBarZones }

macro_rules! deref_zones { ($($t:ty),+) => {$(
    impl Deref for $t { type Target = LightBarZones; fn deref(&self) -> &LightBarZones { &self.zones } }
    impl DerefMut for $t { fn deref_mut(&mut self) -> &mut LightBarZones { &mut self.zones } }
)+}; }
deref_zones!(LightBarHwState, LightBarPreset);

pub fn white_duty(brightness: u8, kelvin: u16) -> (u8, u8) {
    let total = (f64::from(brightness.min(100)) * 0.7 / 100.0 * 255.0).round() as u16;
    let cool = (f64::from(total) * f64::from(kelvin.clamp(2700, 6500) - 2700) / 3800.0).round() as u16;
    (cool as u8, (total - cool) as u8)
}

pub fn duty_to_brightness_kelvin(cool: u8, warm: u8) -> (bool, u8, u16) {
    let total = u16::from(cool) + u16::from(warm);
    if total == 0 { return (false, 0, 4600); }
    let b = ((f64::from(total) * 100.0) / (0.7 * 255.0)).round().clamp(1.0, 100.0) as u8;
    let k = (2700.0 + (f64::from(cool) / f64::from(total)) * 3800.0).round().clamp(2700.0, 6500.0) as u16;
    (true, b, k)
}

pub fn rgb_report(effect: Effect, r: u8, g: u8, b: u8) -> [u8; REPORT_LEN] {
    let mut buf = [0u8; REPORT_LEN];
    (buf[0], buf[1], buf[5], buf[8], buf[9], buf[10], buf[11]) = (REPORT_ID, 0x35, effect as u8, 0x01, r, g, b);
    buf
}

pub fn white_report(cool: u8, warm: u8) -> [u8; REPORT_LEN] {
    let mut buf = [0u8; REPORT_LEN];
    (buf[0], buf[1], buf[2], buf[5], buf[8], buf[9], buf[10]) = (REPORT_ID, 0x35, 0x01, 0x01, 0x01, cool, warm);
    buf
}

pub fn off_reports() -> [[u8; REPORT_LEN]; 2] { [white_report(0, 0), rgb_report(Effect::Static, 0, 0, 0)] }

fn cstr(slice: &[u8]) -> Option<String> {
    let s = String::from_utf8_lossy(&slice[..slice.iter().position(|&b| b == 0).unwrap_or(slice.len())]).trim().to_string();
    (!s.is_empty()).then_some(s)
}

pub struct LightBar { dev: HidDevice }
pub fn find() -> Vec<LightBar> {
    MonitorRegistry::global().usb_of(UsbKind::LightBar).flat_map(|u| hid::enumerate(&HidFilter { vid: u.vid, pid: u.pid, ..HID_FILTER })).map(|dev| LightBar { dev }).collect()
}

impl LightBar {
    pub fn path(&self) -> &str { self.dev.path() }
    pub fn serial(&self) -> Option<&str> { self.dev.serial() }

    fn read_command(&mut self, cmd: u8, subcmd: u8) -> Result<[u8; REPORT_LEN]> {
        let mut q = [0u8; REPORT_LEN];
        (q[0], q[1], q[2]) = (REPORT_ID, cmd, subcmd);
        self.dev.flush_input();
        self.dev.set_output_report(&q)?;
        q[1] = cmd | 0x80;
        self.dev.set_output_report(&q)?;
        let mut resp = [0u8; REPORT_LEN];
        self.dev.read_exact_timeout(&mut resp, Duration::from_millis(500))?;
        Ok(resp)
    }

    pub fn read_firmware(&mut self) -> Result<Option<String>> { Ok(cstr(&self.read_command(0x02, 0x00)?[2..])) }
    pub fn read_model(&mut self) -> Result<Option<String>> { Ok(cstr(&self.read_command(0x08, 0x00)?[2..])) }
    pub fn read_overpower(&mut self) -> Result<bool> { Ok(self.read_command(0x42, 0x01)?[2] != 0) }
    pub fn read_ct(&mut self) -> Result<(u8, u8)> { let r = self.read_command(0x31, 0x01)?; Ok((r[10], r[11])) }
    pub fn read_rgb(&mut self) -> Result<(u8, u8, u8)> { let r = self.read_command(0x31, 0x00)?; Ok((r[10], r[11], r[12])) }
    pub fn read_rgb_effect(&mut self) -> Result<u8> { Ok(self.read_command(0x32, 0x00)?[6]) }

    pub fn read_hw_state(&mut self) -> LightBarHwState {
        let mut s = LightBarHwState { path: self.path().into(), serial: self.serial().map(str::to_string), ..Default::default() };
        (s.model, s.firmware, s.overpower) = (self.read_model().ok().flatten(), self.read_firmware().ok().flatten(), self.read_overpower().unwrap_or(false));
        if let Ok((c, w)) = self.read_ct() { let (on, b, k) = duty_to_brightness_kelvin(c, w); s.zones.front_on = on; if on { (s.zones.brightness, s.zones.kelvin) = (b, k); } }
        if let Ok(id) = self.read_rgb_effect() { s.zones.rgb_on = id != 0; if id != 0 { s.zones.effect = Effect::from_id(id); } }
        if let Ok((r, g, b)) = self.read_rgb() && (r | g | b) != 0 { (s.zones.r, s.zones.g, s.zones.b) = (r, g, b); }
        s
    }

    pub fn set_white(&mut self, brightness: u8, kelvin: u16) -> Result<()> { let (c, w) = white_duty(brightness, kelvin); self.dev.write_report(&white_report(c, w)) }
    pub fn set_front_off(&mut self) -> Result<()> { self.dev.write_report(&white_report(0, 0)) }
    pub fn set_rgb(&mut self, effect: Effect, r: u8, g: u8, b: u8) -> Result<()> { self.dev.write_report(&rgb_report(effect, r, g, b)) }
    pub fn set_rgb_off(&mut self) -> Result<()> { self.dev.write_report(&rgb_report(Effect::Static, 0, 0, 0)) }
    pub fn apply_zones(&mut self, z: &LightBarZones) -> Result<()> {
        if z.front_on && z.brightness > 0 { self.set_white(z.brightness, z.kelvin)?; } else { self.set_front_off()?; }
        if z.rgb_on { self.set_rgb(z.effect, z.r, z.g, z.b) } else { self.set_rgb_off() }
    }
    pub fn off(&mut self) -> Result<()> { for r in off_reports() { self.dev.write_report(&r)?; } Ok(()) }
}

pub fn default_presets() -> Vec<LightBarPreset> {
    let p = |name: &str, front_on, brightness, kelvin, rgb_on, effect, (r, g, b)| LightBarPreset { name: name.into(), zones: LightBarZones { front_on, brightness, kelvin, rgb_on, effect, r, g, b } };
    vec![
        p("Reading", true, 80, 4500, false, Effect::Static, (0, 0, 0)), p("Gaming", true, 60, 5500, true, Effect::Cycle, (235, 111, 146)),
        p("Night", true, 30, 3000, true, Effect::Static, (196, 167, 231)), p("Movie", true, 40, 3500, true, Effect::Breath, (49, 116, 143)),
        p("Music", false, 50, 4500, true, Effect::Rainbow, (156, 207, 216)), p("User 1", true, 70, 4600, false, Effect::Static, (255, 255, 255)),
        p("User 2", true, 70, 5000, true, Effect::Static, (246, 193, 119)),
    ]
}

pub fn load_presets_for(serial: Option<&str>) -> Vec<LightBarPreset> {
    load_json::<BTreeMap<String, Vec<LightBarPreset>>>("lightbar_presets.json")
        .remove(serial.filter(|s| !s.trim().is_empty()).unwrap_or("default")).filter(|v| !v.is_empty()).unwrap_or_else(default_presets)
}

pub fn save_presets_for(serial: Option<&str>, presets: &[LightBarPreset]) -> Result<()> {
    let mut map: BTreeMap<String, Vec<LightBarPreset>> = load_json("lightbar_presets.json");
    map.insert(serial.filter(|s| !s.trim().is_empty()).unwrap_or("default").into(), presets.to_vec());
    save_json("lightbar_presets.json", &map)
}

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)] #[serde(rename_all = "kebab-case")]
pub enum LightBarAutoMode { #[default] None, AppSync, Schedule }
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)] #[serde(rename_all = "kebab-case")]
pub enum LightBarAutoOff { #[default] None, FollowScreenOff, FollowSuspend }
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LightBarAppRule { pub process_match: String, pub preset_name: String, pub enabled: bool }
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LightBarScheduleSlot { pub start_hour: u8, pub start_min: u8, pub end_hour: u8, pub end_min: u8, pub preset_name: String, pub enabled: bool }

impl LightBarScheduleSlot {
    pub fn contains_minute(&self, minute_of_day: u16) -> bool {
        if minute_of_day >= 1440 { return false; }
        let s = u16::from(self.start_hour.min(23)) * 60 + u16::from(self.start_min.min(59));
        let e = u16::from(self.end_hour.min(23)) * 60 + u16::from(self.end_min.min(59));
        s != e && if s < e { minute_of_day >= s && minute_of_day < e } else { minute_of_day >= s || minute_of_day < e }
    }
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct LightBarAutoConfig { pub mode: LightBarAutoMode, pub auto_off: LightBarAutoOff, #[serde(default)] pub app_rules: Vec<LightBarAppRule>, #[serde(default)] pub schedule_slots: Vec<LightBarScheduleSlot> }

pub fn load_auto_config() -> LightBarAutoConfig { load_json("lightbar_auto.json") }
pub fn save_auto_config(cfg: &LightBarAutoConfig) -> Result<()> { save_json("lightbar_auto.json", cfg) }

pub fn active_schedule_preset(cfg: &LightBarAutoConfig, hour: u8, minute: u8) -> Option<&LightBarScheduleSlot> {
    if cfg.mode != LightBarAutoMode::Schedule || hour >= 24 || minute >= 60 { return None; }
    let m = u16::from(hour) * 60 + u16::from(minute);
    cfg.schedule_slots.iter().find(|s| s.enabled && s.contains_minute(m))
}
