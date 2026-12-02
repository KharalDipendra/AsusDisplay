//! ASUS monitor light bar over USB HID (`0b05:1ac8`), reverse engineered from `ScreenLightBarHid.dll`
//! and `LightBarLightingPage` / `AdvanceSettingsPage` / `LBScheduleManager`.
//!
//! Every transfer is a 65-byte report whose first byte is report id `0xEC`.
//! Front White CT light (`subcmd = 0x01`) and Back Aura RGB (`subcmd = 0x00`) are independent.

use std::collections::BTreeMap;
use std::fs;
use std::path::PathBuf;

use serde::{Deserialize, Serialize};

pub const VID: u16 = 0x0B05;
pub const PID: u16 = 0x1AC8;

const REPORT_ID: u8 = 0xEC;
const REPORT_LEN: usize = 65;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Effect {
    Static = 1,
    Breath = 2,
    Strobe = 3,
    Cycle = 4,
    Rainbow = 5,
}

impl Effect {
    pub fn parse(s: &str) -> Option<Self> {
        match s.trim().to_ascii_lowercase().as_str() {
            "static" => Some(Self::Static),
            "breath" | "breathing" => Some(Self::Breath),
            "strobe" | "strobing" => Some(Self::Strobe),
            "cycle" | "color-cycle" => Some(Self::Cycle),
            "rainbow" => Some(Self::Rainbow),
            _ => None,
        }
    }

    pub fn from_id(id: u8) -> Self {
        match id {
            2 => Self::Breath,
            3 => Self::Strobe,
            4 => Self::Cycle,
            5 => Self::Rainbow,
            _ => Self::Static,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LightBarHwState {
    pub path: String,
    pub serial: Option<String>,
    pub model: Option<String>,
    pub firmware: Option<String>,
    pub overpower: bool,
    pub front_on: bool,
    pub brightness: u8,
    pub kelvin: u16,
    pub rgb_on: bool,
    pub effect: Effect,
    pub r: u8,
    pub g: u8,
    pub b: u8,
}

impl Default for LightBarHwState {
    fn default() -> Self {
        Self {
            path: String::new(),
            serial: None,
            model: None,
            firmware: None,
            overpower: false,
            front_on: false,
            brightness: 70,
            kelvin: 4600,
            rgb_on: false,
            effect: Effect::Static,
            r: 196,
            g: 167,
            b: 231,
        }
    }
}

/// Splits a 0-100 brightness and 2700-6500 K temperature into cool/warm duty bytes
/// (`SLB_ComputeCtValues`): the app caps brightness at 70 % of the slider.
pub fn white_duty(brightness: u8, kelvin: u16) -> (u8, u8) {
    let kelvin = kelvin.clamp(2700, 6500);
    let total = (f64::from(brightness.min(100)) * 0.7 / 100.0 * 255.0).round() as u16;
    let cool = (f64::from(total) * f64::from(kelvin - 2700) / 3800.0).round() as u16;
    (cool as u8, (total - cool) as u8)
}

/// Inverse of [`white_duty`] to reconstruct UI sliders from hardware CT readback.
pub fn duty_to_brightness_kelvin(cool: u8, warm: u8) -> (bool, u8, u16) {
    let total = u16::from(cool) + u16::from(warm);
    if total == 0 {
        return (false, 0, 4600);
    }
    let brightness = ((f64::from(total) * 100.0) / (0.7 * 255.0)).round().clamp(1.0, 100.0) as u8;
    let kelvin = (2700.0 + (f64::from(cool) / f64::from(total)) * 3800.0)
        .round()
        .clamp(2700.0, 6500.0) as u16;
    (true, brightness, kelvin)
}

/// Report bytes (after the id) for a static/animated RGB back-light command.
pub fn rgb_report(effect: Effect, r: u8, g: u8, b: u8) -> [u8; REPORT_LEN] {
    let mut buf = [0u8; REPORT_LEN];
    buf[0] = REPORT_ID;
    buf[1] = 0x35;
    buf[5] = effect as u8;
    buf[8] = 0x01;
    buf[9] = r;
    buf[10] = g;
    buf[11] = b;
    buf
}

/// Report bytes for white front light from cool/warm duty values.
pub fn white_report(cool: u8, warm: u8) -> [u8; REPORT_LEN] {
    let mut buf = [0u8; REPORT_LEN];
    buf[0] = REPORT_ID;
    buf[1] = 0x35;
    buf[2] = 0x01;
    buf[5] = 0x01;
    buf[8] = 0x01;
    buf[9] = cool;
    buf[10] = warm;
    buf
}

fn cstr(slice: &[u8]) -> Option<String> {
    let end = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
    let s = String::from_utf8_lossy(&slice[..end]).trim().to_string();
    (!s.is_empty()).then_some(s)
}

// ---------- Persistent Presets & Automation ----------

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct LightBarPreset {
    pub name: String,
    pub front_on: bool,
    pub brightness: u8,
    pub kelvin: u16,
    pub rgb_on: bool,
    pub effect: Effect,
    pub r: u8,
    pub g: u8,
    pub b: u8,
}

pub fn default_presets() -> Vec<LightBarPreset> {
    vec![
        LightBarPreset { name: "Reading".into(), front_on: true, brightness: 80, kelvin: 4500, rgb_on: false, effect: Effect::Static, r: 0, g: 0, b: 0 },
        LightBarPreset { name: "Gaming".into(), front_on: true, brightness: 60, kelvin: 5500, rgb_on: true, effect: Effect::Cycle, r: 235, g: 111, b: 146 },
        LightBarPreset { name: "Night".into(), front_on: true, brightness: 30, kelvin: 3000, rgb_on: true, effect: Effect::Static, r: 196, g: 167, b: 231 },
        LightBarPreset { name: "Movie".into(), front_on: true, brightness: 40, kelvin: 3500, rgb_on: true, effect: Effect::Breath, r: 49, g: 116, b: 143 },
        LightBarPreset { name: "Music".into(), front_on: false, brightness: 50, kelvin: 4500, rgb_on: true, effect: Effect::Rainbow, r: 156, g: 207, b: 216 },
        LightBarPreset { name: "User 1".into(), front_on: true, brightness: 70, kelvin: 4600, rgb_on: false, effect: Effect::Static, r: 255, g: 255, b: 255 },
        LightBarPreset { name: "User 2".into(), front_on: true, brightness: 70, kelvin: 5000, rgb_on: true, effect: Effect::Static, r: 246, g: 193, b: 119 },
    ]
}

fn presets_path() -> PathBuf {
    crate::config_dir().join("lightbar_presets.json")
}

pub fn load_presets_for(serial: Option<&str>) -> Vec<LightBarPreset> {
    let key = serial.filter(|s| !s.trim().is_empty()).unwrap_or("default");
    let Ok(text) = fs::read_to_string(presets_path()) else {
        return default_presets();
    };
    let Ok(map) = serde_json::from_str::<BTreeMap<String, Vec<LightBarPreset>>>(&text) else {
        return default_presets();
    };
    map.get(key)
        .filter(|v| !v.is_empty())
        .cloned()
        .unwrap_or_else(default_presets)
}

pub fn save_presets_for(serial: Option<&str>, presets: &[LightBarPreset]) -> Result<(), String> {
    let key = serial.filter(|s| !s.trim().is_empty()).unwrap_or("default").to_string();
    let path = presets_path();
    let mut map: BTreeMap<String, Vec<LightBarPreset>> = fs::read_to_string(&path)
        .ok()
        .and_then(|t| serde_json::from_str(&t).ok())
        .unwrap_or_default();
    map.insert(key, presets.to_vec());
    let json = serde_json::to_string_pretty(&map).map_err(|e| e.to_string())?;
    fs::write(&path, json).map_err(|e| format!("{}: {e}", path.display()))
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum LightBarAutoMode {
    None,
    AppSync,
    Schedule,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum LightBarAutoOff {
    None,
    FollowScreenOff,
    FollowSuspend,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct LightBarAppRule {
    pub process_match: String,
    pub preset_name: String,
    pub enabled: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct LightBarScheduleSlot {
    pub start_hour: u8,
    pub start_min: u8,
    pub end_hour: u8,
    pub end_min: u8,
    pub preset_name: String,
    pub enabled: bool,
}

impl LightBarScheduleSlot {
    pub fn contains_minute(&self, minute_of_day: u16) -> bool {
        let start = u16::from(self.start_hour) * 60 + u16::from(self.start_min);
        let end = u16::from(self.end_hour) * 60 + u16::from(self.end_min);
        if start == end {
            return false;
        }
        if start < end {
            minute_of_day >= start && minute_of_day < end
        } else {
            minute_of_day >= start || minute_of_day < end
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct LightBarAutoConfig {
    pub mode: LightBarAutoMode,
    pub auto_off: LightBarAutoOff,
    #[serde(default)]
    pub app_rules: Vec<LightBarAppRule>,
    #[serde(default)]
    pub schedule_slots: Vec<LightBarScheduleSlot>,
}

impl Default for LightBarAutoConfig {
    fn default() -> Self {
        Self {
            mode: LightBarAutoMode::None,
            auto_off: LightBarAutoOff::None,
            app_rules: Vec::new(),
            schedule_slots: Vec::new(),
        }
    }
}

fn auto_config_path() -> PathBuf {
    crate::config_dir().join("lightbar_auto.json")
}

pub fn load_auto_config() -> LightBarAutoConfig {
    fs::read_to_string(auto_config_path())
        .ok()
        .and_then(|t| serde_json::from_str(&t).ok())
        .unwrap_or_default()
}

pub fn save_auto_config(cfg: &LightBarAutoConfig) -> Result<(), String> {
    let path = auto_config_path();
    let json = serde_json::to_string_pretty(cfg).map_err(|e| e.to_string())?;
    fs::write(&path, json).map_err(|e| format!("{}: {e}", path.display()))
}

pub fn active_schedule_preset(cfg: &LightBarAutoConfig, hour: u8, minute: u8) -> Option<&LightBarScheduleSlot> {
    if cfg.mode != LightBarAutoMode::Schedule {
        return None;
    }
    let m = u16::from(hour) * 60 + u16::from(minute);
    cfg.schedule_slots.iter().find(|s| s.enabled && s.contains_minute(m))
}

#[cfg(target_os = "linux")]
pub use linux::{LightBar, find};

#[cfg(target_os = "linux")]
mod linux {
    use std::fs::{self, File, OpenOptions};
    use std::io::{Read, Write};
    use std::path::PathBuf;

    use super::{
        Effect, LightBarHwState, PID, REPORT_ID, REPORT_LEN, VID, cstr, duty_to_brightness_kelvin,
        rgb_report, white_duty, white_report,
    };

    pub struct LightBar {
        path: String,
        serial: Option<String>,
        file: File,
    }

    pub fn find() -> Vec<LightBar> {
        let Ok(entries) = fs::read_dir("/sys/class/hidraw") else {
            return Vec::new();
        };
        let want = format!("{VID:04X}:{PID:04X}");
        let mut bars = Vec::new();
        for entry in entries.flatten() {
            let uevent = entry.path().join("device/uevent");
            let Ok(text) = fs::read_to_string(&uevent) else { continue };
            if !text.lines().any(|l| l.strip_prefix("HID_ID=").is_some_and(|id| id.to_uppercase().contains(&want))) {
                continue;
            }
            let serial = text
                .lines()
                .find_map(|l| l.strip_prefix("HID_UNIQ="))
                .map(|s| s.trim().to_string())
                .filter(|s| !s.is_empty());
            let dev = PathBuf::from("/dev").join(entry.file_name());
            if let Ok(file) = OpenOptions::new().read(true).write(true).open(&dev) {
                bars.push(LightBar {
                    path: dev.to_string_lossy().into_owned(),
                    serial,
                    file,
                });
            }
        }
        bars
    }

    impl LightBar {
        pub fn path(&self) -> &str {
            &self.path
        }

        pub fn serial(&self) -> Option<&str> {
            self.serial.as_deref()
        }

        fn send(&mut self, report: [u8; REPORT_LEN]) -> Result<(), String> {
            self.file.write_all(&report).map_err(|e| format!("{}: {e}", self.path))
        }

        fn read_command(&mut self, cmd: u8, subcmd: u8) -> Result<[u8; REPORT_LEN], String> {
            let mut query = [0u8; REPORT_LEN];
            query[0] = REPORT_ID;
            query[1] = cmd;
            query[2] = subcmd;
            self.send(query)?;
            query[1] = cmd | 0x80;
            self.send(query)?;
            let mut resp = [0u8; REPORT_LEN];
            self.file.read_exact(&mut resp).map_err(|e| format!("{}: {e}", self.path))?;
            Ok(resp)
        }

        pub fn read_firmware(&mut self) -> Result<Option<String>, String> {
            Ok(cstr(&self.read_command(0x02, 0x00)?[2..]))
        }

        pub fn read_model(&mut self) -> Result<Option<String>, String> {
            Ok(cstr(&self.read_command(0x08, 0x00)?[2..]))
        }

        pub fn read_overpower(&mut self) -> Result<bool, String> {
            Ok(self.read_command(0x42, 0x01)?[2] != 0)
        }

        pub fn read_ct(&mut self) -> Result<(u8, u8), String> {
            let r = self.read_command(0x31, 0x01)?;
            Ok((r[10], r[11]))
        }

        pub fn read_rgb(&mut self) -> Result<(u8, u8, u8), String> {
            let r = self.read_command(0x31, 0x00)?;
            Ok((r[10], r[11], r[12]))
        }

        pub fn read_rgb_effect(&mut self) -> Result<u8, String> {
            Ok(self.read_command(0x32, 0x00)?[6])
        }

        pub fn read_hw_state(&mut self) -> LightBarHwState {
            let mut s = LightBarHwState {
                path: self.path.clone(),
                serial: self.serial.clone(),
                ..Default::default()
            };
            s.model = self.read_model().ok().flatten();
            s.firmware = self.read_firmware().ok().flatten();
            s.overpower = self.read_overpower().unwrap_or(false);
            if let Ok((cool, warm)) = self.read_ct() {
                let (on, b, k) = duty_to_brightness_kelvin(cool, warm);
                s.front_on = on;
                if on {
                    s.brightness = b;
                    s.kelvin = k;
                }
            }
            if let Ok(eff_id) = self.read_rgb_effect() {
                s.rgb_on = eff_id != 0;
                if eff_id != 0 {
                    s.effect = Effect::from_id(eff_id);
                }
            }
            if let Ok((r, g, b)) = self.read_rgb()
                && (r != 0 || g != 0 || b != 0)
            {
                (s.r, s.g, s.b) = (r, g, b);
            }
            s
        }

        pub fn set_white(&mut self, brightness: u8, kelvin: u16) -> Result<(), String> {
            let (cool, warm) = white_duty(brightness, kelvin);
            self.send(white_report(cool, warm))
        }

        pub fn set_front_off(&mut self) -> Result<(), String> {
            self.send(white_report(0, 0))
        }

        pub fn set_rgb(&mut self, effect: Effect, r: u8, g: u8, b: u8) -> Result<(), String> {
            self.send(rgb_report(effect, r, g, b))
        }

        pub fn set_rgb_off(&mut self) -> Result<(), String> {
            self.send(rgb_report(Effect::Static, 0, 0, 0))
        }

        pub fn off(&mut self) -> Result<(), String> {
            self.set_front_off()?;
            self.set_rgb_off()
        }
    }
}

#[cfg(windows)]
pub use windows::{LightBar, find};

#[cfg(windows)]
mod windows {
    use std::fs::{File, OpenOptions};
    use std::io::{Read, Write};
    use std::mem::{size_of, zeroed};
    use std::os::windows::io::AsRawHandle;
    use std::ptr::{null, null_mut};

    use windows_sys::Win32::Devices::DeviceAndDriverInstallation::{
        DIGCF_DEVICEINTERFACE, DIGCF_PRESENT, SP_DEVICE_INTERFACE_DATA,
        SP_DEVICE_INTERFACE_DETAIL_DATA_W, SetupDiDestroyDeviceInfoList,
        SetupDiEnumDeviceInterfaces, SetupDiGetClassDevsW, SetupDiGetDeviceInterfaceDetailW,
    };
    use windows_sys::Win32::Devices::HumanInterfaceDevice::{
        HidD_FlushQueue, HidD_GetHidGuid, HidD_GetSerialNumberString, HidD_SetOutputReport,
    };

    use super::{
        Effect, LightBarHwState, PID, REPORT_ID, REPORT_LEN, VID, cstr, duty_to_brightness_kelvin,
        rgb_report, white_duty, white_report,
    };

    pub struct LightBar {
        path: String,
        serial: Option<String>,
        file: File,
    }

    pub fn find() -> Vec<LightBar> {
        let mut guid = unsafe { zeroed() };
        unsafe { HidD_GetHidGuid(&mut guid) };

        let dev_info = unsafe {
            SetupDiGetClassDevsW(&guid, null(), null_mut(), DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)
        };
        if dev_info == -1 || dev_info == 0 {
            return Vec::new();
        }

        let want = format!("vid_{VID:04x}&pid_{PID:04x}");
        let mut bars = Vec::new();
        let mut index = 0u32;

        loop {
            let mut iface: SP_DEVICE_INTERFACE_DATA = unsafe { zeroed() };
            iface.cbSize = size_of::<SP_DEVICE_INTERFACE_DATA>() as u32;
            if unsafe { SetupDiEnumDeviceInterfaces(dev_info, null(), &guid, index, &mut iface) } == 0 {
                break;
            }
            index += 1;

            let mut required = 0u32;
            unsafe {
                SetupDiGetDeviceInterfaceDetailW(dev_info, &iface, null_mut(), 0, &mut required, null_mut());
            }
            if required == 0 {
                continue;
            }

            let mut buf = vec![0u32; (required as usize).div_ceil(size_of::<u32>())];
            let detail = buf.as_mut_ptr().cast::<SP_DEVICE_INTERFACE_DETAIL_DATA_W>();
            unsafe {
                (*detail).cbSize = size_of::<SP_DEVICE_INTERFACE_DETAIL_DATA_W>() as u32;
                if SetupDiGetDeviceInterfaceDetailW(dev_info, &iface, detail, required, null_mut(), null_mut()) == 0 {
                    continue;
                }
                let path_ptr = std::ptr::addr_of!((*detail).DevicePath).cast::<u16>();
                let mut len = 0usize;
                while *path_ptr.add(len) != 0 {
                    len += 1;
                }
                let wide = std::slice::from_raw_parts(path_ptr, len);
                let path = String::from_utf16_lossy(wide);
                if !path.to_ascii_lowercase().contains(&want) {
                    continue;
                }
                if let Ok(file) = OpenOptions::new().read(true).write(true).open(&path) {
                    let mut sn_buf = [0u16; 128];
                    let serial = if HidD_GetSerialNumberString(file.as_raw_handle(), sn_buf.as_mut_ptr().cast(), (sn_buf.len() * 2) as u32) {
                        let slen = sn_buf.iter().position(|&c| c == 0).unwrap_or(sn_buf.len());
                        let s = String::from_utf16_lossy(&sn_buf[..slen]).trim().to_string();
                        (!s.is_empty()).then_some(s)
                    } else {
                        None
                    };
                    bars.push(LightBar { path, serial, file });
                }
            }
        }

        unsafe { SetupDiDestroyDeviceInfoList(dev_info) };
        bars
    }

    impl LightBar {
        pub fn path(&self) -> &str {
            &self.path
        }

        pub fn serial(&self) -> Option<&str> {
            self.serial.as_deref()
        }

        fn send(&mut self, report: [u8; REPORT_LEN]) -> Result<(), String> {
            self.file.write_all(&report).map_err(|e| format!("{}: {e}", self.path))
        }

        fn read_command(&mut self, cmd: u8, subcmd: u8) -> Result<[u8; REPORT_LEN], String> {
            let handle = self.file.as_raw_handle();
            let mut query = [0u8; REPORT_LEN];
            query[0] = REPORT_ID;
            query[1] = cmd;
            query[2] = subcmd;
            // SAFETY: valid HID handle and 65-byte report buffers.
            unsafe {
                HidD_FlushQueue(handle);
                if !HidD_SetOutputReport(handle, query.as_ptr().cast(), query.len() as u32) {
                    return Err(format!("{}: HidD_SetOutputReport failed", self.path));
                }
                query[1] = cmd | 0x80;
                if !HidD_SetOutputReport(handle, query.as_ptr().cast(), query.len() as u32) {
                    return Err(format!("{}: HidD_SetOutputReport(2) failed", self.path));
                }
            }
            let mut resp = [0u8; REPORT_LEN];
            self.file.read_exact(&mut resp).map_err(|e| format!("{}: {e}", self.path))?;
            Ok(resp)
        }

        pub fn read_firmware(&mut self) -> Result<Option<String>, String> {
            Ok(cstr(&self.read_command(0x02, 0x00)?[2..]))
        }

        pub fn read_model(&mut self) -> Result<Option<String>, String> {
            Ok(cstr(&self.read_command(0x08, 0x00)?[2..]))
        }

        pub fn read_overpower(&mut self) -> Result<bool, String> {
            Ok(self.read_command(0x42, 0x01)?[2] != 0)
        }

        pub fn read_ct(&mut self) -> Result<(u8, u8), String> {
            let r = self.read_command(0x31, 0x01)?;
            Ok((r[10], r[11]))
        }

        pub fn read_rgb(&mut self) -> Result<(u8, u8, u8), String> {
            let r = self.read_command(0x31, 0x00)?;
            Ok((r[10], r[11], r[12]))
        }

        pub fn read_rgb_effect(&mut self) -> Result<u8, String> {
            Ok(self.read_command(0x32, 0x00)?[6])
        }

        pub fn read_hw_state(&mut self) -> LightBarHwState {
            let mut s = LightBarHwState {
                path: self.path.clone(),
                serial: self.serial.clone(),
                ..Default::default()
            };
            s.model = self.read_model().ok().flatten();
            s.firmware = self.read_firmware().ok().flatten();
            s.overpower = self.read_overpower().unwrap_or(false);
            if let Ok((cool, warm)) = self.read_ct() {
                let (on, b, k) = duty_to_brightness_kelvin(cool, warm);
                s.front_on = on;
                if on {
                    s.brightness = b;
                    s.kelvin = k;
                }
            }
            if let Ok(eff_id) = self.read_rgb_effect() {
                s.rgb_on = eff_id != 0;
                if eff_id != 0 {
                    s.effect = Effect::from_id(eff_id);
                }
            }
            if let Ok((r, g, b)) = self.read_rgb()
                && (r != 0 || g != 0 || b != 0)
            {
                (s.r, s.g, s.b) = (r, g, b);
            }
            s
        }

        pub fn set_white(&mut self, brightness: u8, kelvin: u16) -> Result<(), String> {
            let (cool, warm) = white_duty(brightness, kelvin);
            self.send(white_report(cool, warm))
        }

        pub fn set_front_off(&mut self) -> Result<(), String> {
            self.send(white_report(0, 0))
        }

        pub fn set_rgb(&mut self, effect: Effect, r: u8, g: u8, b: u8) -> Result<(), String> {
            self.send(rgb_report(effect, r, g, b))
        }

        pub fn set_rgb_off(&mut self) -> Result<(), String> {
            self.send(rgb_report(Effect::Static, 0, 0, 0))
        }

        pub fn off(&mut self) -> Result<(), String> {
            self.set_front_off()?;
            self.set_rgb_off()
        }
    }
}

#[cfg(not(any(target_os = "linux", windows)))]
pub struct LightBar;

#[cfg(not(any(target_os = "linux", windows)))]
pub fn find() -> Vec<LightBar> {
    Vec::new()
}

#[cfg(not(any(target_os = "linux", windows)))]
impl LightBar {
    pub fn path(&self) -> &str { "" }
    pub fn serial(&self) -> Option<&str> { None }
    pub fn read_hw_state(&mut self) -> LightBarHwState { LightBarHwState::default() }
    pub fn set_white(&mut self, _brightness: u8, _kelvin: u16) -> Result<(), String> { Err("unsupported OS".into()) }
    pub fn set_front_off(&mut self) -> Result<(), String> { Err("unsupported OS".into()) }
    pub fn set_rgb(&mut self, _effect: Effect, _r: u8, _g: u8, _b: u8) -> Result<(), String> { Err("unsupported OS".into()) }
    pub fn set_rgb_off(&mut self) -> Result<(), String> { Err("unsupported OS".into()) }
    pub fn off(&mut self) -> Result<(), String> { Err("unsupported OS".into()) }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn white_duty_splits_and_caps() {
        assert_eq!(white_duty(100, 6500), (179, 0));
        assert_eq!(white_duty(100, 2700), (0, 179));
        assert_eq!(white_duty(0, 5000), (0, 0));
        let (c, w) = white_duty(100, 4600);
        assert_eq!(u16::from(c) + u16::from(w), 179);

        let (on, b, k) = duty_to_brightness_kelvin(179, 0);
        assert!(on && b == 100 && k == 6500);
        assert!(!duty_to_brightness_kelvin(0, 0).0);
    }

    #[test]
    fn report_framing() {
        let r = rgb_report(Effect::Breath, 10, 20, 30);
        assert_eq!(r[0], REPORT_ID);
        assert_eq!((r[1], r[5], r[8]), (0x35, 2, 1));
        assert_eq!(&r[9..12], &[10, 20, 30]);
        let w = white_report(100, 50);
        assert_eq!((w[2], w[9], w[10]), (1, 100, 50));
    }

    #[test]
    fn schedule_slot_wrap_and_match() {
        let cfg = LightBarAutoConfig {
            mode: LightBarAutoMode::Schedule,
            auto_off: LightBarAutoOff::None,
            app_rules: Vec::new(),
            schedule_slots: vec![LightBarScheduleSlot {
                start_hour: 22,
                start_min: 0,
                end_hour: 6,
                end_min: 30,
                preset_name: "Night".into(),
                enabled: true,
            }],
        };
        assert_eq!(active_schedule_preset(&cfg, 23, 15).map(|s| s.preset_name.as_str()), Some("Night"));
        assert_eq!(active_schedule_preset(&cfg, 5, 45).map(|s| s.preset_name.as_str()), Some("Night"));
        assert!(active_schedule_preset(&cfg, 12, 0).is_none());
    }
}
