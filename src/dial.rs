//! ASUS ProArt CaliContrO MCA02 USB HID Dial (`0b05:1ce0`) protocol & VCP 0x0F/0xEB bridge
//! reverse engineered from `ASUSDialHelper.cs` & `OSDControlManager.cs`.

use std::time::Duration;

use serde::{Deserialize, Serialize};

use crate::{Monitor, Result};

pub const VID: u16 = 0x0B05;
pub const PID: u16 = 0x1CE0;

const FEATURE_REPORT_ID: u8 = 0x0A;
const CMD_SET: u8 = 0xC0;
const CMD_GET: u8 = 0xC1;
const SUB_ID: u8 = 0x01;
const SUB_FW: u8 = 0x02;
const SUB_MODE: u8 = 0x03;
const SUB_SIDEBAND: u8 = 0x04;
const SUB_VIBRATION: u8 = 0x05;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum DialMode {
    MicrosoftRadial = 1,
    AsusRadial = 2,
    CaliContrO = 3,
    Calibration = 4,
}

impl DialMode {
    pub fn from_raw(v: u8) -> Option<Self> {
        match v {
            1 => Some(Self::MicrosoftRadial),
            2 => Some(Self::AsusRadial),
            3 => Some(Self::CaliContrO),
            4 => Some(Self::Calibration),
            _ => None,
        }
    }

    pub fn parse(s: &str) -> Option<Self> {
        match s.trim().to_ascii_lowercase().as_str() {
            "ms" | "microsoft" | "microsoft-radial" => Some(Self::MicrosoftRadial),
            "asus" | "asus-radial" => Some(Self::AsusRadial),
            "osd" | "calicontrol" | "calicontro" => Some(Self::CaliContrO),
            "cal" | "calibration" => Some(Self::Calibration),
            _ => None,
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::MicrosoftRadial => "Microsoft Radial",
            Self::AsusRadial => "ASUS Radial",
            Self::CaliContrO => "Monitor OSD (CaliContrO)",
            Self::Calibration => "Calibration",
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct DialInfo {
    pub path: String,
    pub firmware: Option<String>,
    pub uuid: Option<String>,
    pub mode: DialMode,
    pub vibration: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum DialEvent {
    OsdOperate(u16),
}

/// Decodes a CaliContrO Input Report (`Report ID 0x0B` or payload) into monitor VCP `0xEB` (`OSDOperate`) commands.
pub fn parse_input_report(report: &[u8]) -> Vec<DialEvent> {
    let payload = if report.first() == Some(&0x0B) && report.len() >= 5 {
        &report[1..]
    } else {
        report
    };
    if payload.len() < 4 {
        return Vec::new();
    }
    let mut events = Vec::new();
    let dpad = payload[0];
    if dpad & 0x01 != 0 { events.push(DialEvent::OsdOperate(6)); } // Enter
    if dpad & 0x02 != 0 { events.push(DialEvent::OsdOperate(2)); } // Up
    if dpad & 0x04 != 0 { events.push(DialEvent::OsdOperate(4)); } // Right
    if dpad & 0x08 != 0 { events.push(DialEvent::OsdOperate(3)); } // Down
    if dpad & 0x10 != 0 { events.push(DialEvent::OsdOperate(5)); } // Left

    let rotary = i16::from_le_bytes([payload[1], payload[2]]);
    if rotary > 0 {
        events.push(DialEvent::OsdOperate(4)); // CW -> Right/Inc
    } else if rotary < 0 {
        events.push(DialEvent::OsdOperate(5)); // CCW -> Left/Dec
    }

    let btns = payload[3];
    if btns & 0x02 != 0 { events.push(DialEvent::OsdOperate(8)); }  // InputSelect
    if btns & 0x04 != 0 { events.push(DialEvent::OsdOperate(11)); } // Shortcut2
    if btns & 0x08 != 0 { events.push(DialEvent::OsdOperate(10)); } // Shortcut1
    if btns & 0x10 != 0 { events.push(DialEvent::OsdOperate(0)); }  // Close
    events
}

pub fn feature_packet(cmd: u8, subcmd: u8, p1: u8, p2: u8) -> [u8; 32] {
    let mut buf = [0u8; 32];
    buf[0] = FEATURE_REPORT_ID;
    buf[1] = cmd;
    buf[2] = subcmd;
    buf[3] = p1;
    buf[4] = p2;
    buf
}

/// Claims or releases MCA02 dial sideband control on supported ProArt monitors via VCP `0x0F`.
pub fn claim_monitor_dial(mon: &mut Monitor) -> Result<()> {
    let vcp = mon.get_vcp(0x0F)?;
    if (vcp.max & 0xFF) != 254 && (vcp.current & 0xFF) != 1 && vcp.max == 0x0101 {
        mon.set_vcp(0x0F, 0x0101)?;
        std::thread::sleep(Duration::from_millis(100));
    }
    Ok(())
}

#[cfg(target_os = "linux")]
pub use platform::{DialDevice, find};
#[cfg(windows)]
pub use platform::{DialDevice, find};

#[cfg(target_os = "linux")]
mod platform {
    use std::fs::{self, File, OpenOptions};
    use std::io::{ErrorKind, Read};
    use std::os::fd::AsRawFd;
    use std::path::PathBuf;
    use std::time::Duration;

    use super::{
        DialEvent, DialInfo, DialMode, FEATURE_REPORT_ID, PID, SUB_FW, SUB_ID, SUB_MODE,
        SUB_SIDEBAND, SUB_VIBRATION, VID, CMD_GET, CMD_SET, feature_packet, parse_input_report,
    };
    use crate::Result;

    pub struct DialDevice {
        path: String,
        file: File,
    }

    pub fn find() -> Vec<DialDevice> {
        let Ok(entries) = fs::read_dir("/sys/class/hidraw") else {
            return Vec::new();
        };
        let want = format!("{VID:04X}:{PID:04X}");
        let mut out = Vec::new();
        for entry in entries.flatten() {
            let uevent = entry.path().join("device/uevent");
            let Ok(text) = fs::read_to_string(&uevent) else { continue };
            if !text.lines().any(|l| l.strip_prefix("HID_ID=").is_some_and(|id| id.to_uppercase().contains(&want))) {
                continue;
            }
            let dev = PathBuf::from("/dev").join(entry.file_name());
            if let Ok(file) = OpenOptions::new().read(true).write(true).open(&dev) {
                let mut d = DialDevice { path: dev.to_string_lossy().into_owned(), file };
                // Only keep interfaces that answer Feature Report 0x0A.
                if d.get_feature(SUB_MODE).is_ok() {
                    out.push(d);
                }
            }
        }
        out
    }

    fn ioc(dir: u32, kind: u32, nr: u32, size: u32) -> libc::c_ulong {
        ((dir << 30) | (size << 16) | (kind << 8) | nr) as libc::c_ulong
    }

    impl DialDevice {
        pub fn path(&self) -> &str { &self.path }

        fn get_feature(&mut self, subcmd: u8) -> Result<[u8; 32]> {
            let mut req = feature_packet(CMD_GET, subcmd, 0, 0);
            let h = self.file.as_raw_fd();
            // HIDIOCSFEATURE / HIDIOCGFEATURE (0x48 = 'H')
            let s_req = ioc(3, 0x48, 0x06, req.len() as u32);
            let g_req = ioc(3, 0x48, 0x07, req.len() as u32);
            // SAFETY: ioctl passes a 32-byte buffer with leading report ID 0x0A.
            if unsafe { libc::ioctl(h, s_req as _, req.as_mut_ptr()) } < 0 {
                return Err(format!("HIDIOCSFEATURE failed: {}", std::io::Error::last_os_error()));
            }
            std::thread::sleep(Duration::from_millis(50));
            let mut resp = [0u8; 32];
            resp[0] = FEATURE_REPORT_ID;
            if unsafe { libc::ioctl(h, g_req as _, resp.as_mut_ptr()) } < 0 {
                return Err(format!("HIDIOCGFEATURE failed: {}", std::io::Error::last_os_error()));
            }
            Ok(resp)
        }

        fn set_feature(&mut self, subcmd: u8, p1: u8, p2: u8) -> Result<()> {
            let mut req = feature_packet(CMD_SET, subcmd, p1, p2);
            let s_req = ioc(3, 0x48, 0x06, req.len() as u32);
            if unsafe { libc::ioctl(self.file.as_raw_fd(), s_req as _, req.as_mut_ptr()) } < 0 {
                return Err(format!("HIDIOCSFEATURE failed: {}", std::io::Error::last_os_error()));
            }
            Ok(())
        }

        pub fn info(&mut self) -> Result<DialInfo> {
            let mode_raw = self.get_feature(SUB_MODE)?[3];
            let vib_raw = self.get_feature(SUB_VIBRATION).map(|r| r[3] != 0).unwrap_or(false);
            let fw = self.get_feature(SUB_FW).ok().and_then(|r| {
                let s = String::from_utf8_lossy(&r[3..16]).trim_matches('\0').trim().to_string();
                (!s.is_empty()).then_some(s)
            });
            let uuid = self.get_feature(SUB_ID).ok().map(|r| {
                r[3..11].iter().map(|b| format!("{b:02X}")).collect::<String>()
            });
            Ok(DialInfo {
                path: self.path.clone(),
                firmware: fw,
                uuid,
                mode: DialMode::from_raw(mode_raw).unwrap_or(DialMode::CaliContrO),
                vibration: vib_raw,
            })
        }

        pub fn set_mode(&mut self, mode: DialMode) -> Result<()> {
            self.set_feature(SUB_MODE, mode as u8, 0)
        }

        pub fn set_sideband(&mut self, pc: bool) -> Result<()> {
            self.set_feature(SUB_SIDEBAND, u8::from(!pc), 0)
        }

        pub fn set_vibration(&mut self, on: bool) -> Result<()> {
            self.set_feature(SUB_VIBRATION, u8::from(on), 0)
        }

        pub fn poll_events(&mut self) -> Vec<DialEvent> {
            let fd = self.file.as_raw_fd();
            // Non-blocking peek.
            unsafe {
                let flags = libc::fcntl(fd, libc::F_GETFL);
                libc::fcntl(fd, libc::F_SETFL, flags | libc::O_NONBLOCK);
            }
            let mut buf = [0u8; 32];
            match self.file.read(&mut buf) {
                Ok(n) => parse_input_report(&buf[..n]),
                Err(e) if e.kind() == ErrorKind::WouldBlock => Vec::new(),
                Err(_) => Vec::new(),
            }
        }
    }
}

#[cfg(windows)]
mod platform {
    use std::fs::{File, OpenOptions};
    use std::io::Read;
    use std::mem::{size_of, zeroed};
    use std::os::windows::io::AsRawHandle;
    use std::ptr::{null, null_mut};
    use std::time::Duration;

    use windows_sys::Win32::Devices::DeviceAndDriverInstallation::{
        DIGCF_DEVICEINTERFACE, DIGCF_PRESENT, SP_DEVICE_INTERFACE_DATA,
        SP_DEVICE_INTERFACE_DETAIL_DATA_W, SetupDiDestroyDeviceInfoList,
        SetupDiEnumDeviceInterfaces, SetupDiGetClassDevsW, SetupDiGetDeviceInterfaceDetailW,
    };
    use windows_sys::Win32::Devices::HumanInterfaceDevice::{
        HIDP_CAPS, HidD_FreePreparsedData, HidD_GetFeature, HidD_GetHidGuid, HidD_GetPreparsedData,
        HidD_SetFeature, HidP_GetCaps,
    };

    use super::{
        CMD_GET, CMD_SET, DialEvent, DialInfo, DialMode, FEATURE_REPORT_ID, PID, SUB_FW, SUB_ID,
        SUB_MODE, SUB_SIDEBAND, SUB_VIBRATION, VID, feature_packet, parse_input_report,
    };
    use crate::Result;

    pub struct DialDevice {
        path: String,
        file: File,
    }

    pub fn find() -> Vec<DialDevice> {
        let mut guid = unsafe { zeroed() };
        unsafe { HidD_GetHidGuid(&mut guid) };
        let dev_info = unsafe {
            SetupDiGetClassDevsW(&guid, null(), null_mut(), DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)
        };
        if dev_info == -1 || dev_info == 0 {
            return Vec::new();
        }

        let want = format!("vid_{VID:04x}&pid_{PID:04x}");
        let mut out = Vec::new();
        let mut index = 0u32;

        loop {
            let mut iface: SP_DEVICE_INTERFACE_DATA = unsafe { zeroed() };
            iface.cbSize = size_of::<SP_DEVICE_INTERFACE_DATA>() as u32;
            if unsafe { SetupDiEnumDeviceInterfaces(dev_info, null(), &guid, index, &mut iface) } == 0 {
                break;
            }
            index += 1;

            let mut required = 0u32;
            unsafe { SetupDiGetDeviceInterfaceDetailW(dev_info, &iface, null_mut(), 0, &mut required, null_mut()); }
            if required == 0 { continue; }

            let mut buf = vec![0u32; (required as usize).div_ceil(size_of::<u32>())];
            let detail = buf.as_mut_ptr().cast::<SP_DEVICE_INTERFACE_DETAIL_DATA_W>();
            unsafe {
                (*detail).cbSize = size_of::<SP_DEVICE_INTERFACE_DETAIL_DATA_W>() as u32;
                if SetupDiGetDeviceInterfaceDetailW(dev_info, &iface, detail, required, null_mut(), null_mut()) == 0 {
                    continue;
                }
                let path_ptr = std::ptr::addr_of!((*detail).DevicePath).cast::<u16>();
                let mut len = 0usize;
                while *path_ptr.add(len) != 0 { len += 1; }
                let path = String::from_utf16_lossy(std::slice::from_raw_parts(path_ptr, len));
                if !path.to_ascii_lowercase().contains(&want) {
                    continue;
                }
                if let Ok(file) = OpenOptions::new().read(true).write(true).open(&path) {
                    let handle = file.as_raw_handle();
                    let mut pp = 0isize;
                    if HidD_GetPreparsedData(handle, &mut pp) {
                        let mut caps: HIDP_CAPS = zeroed();
                        let _ = HidP_GetCaps(pp, &mut caps);
                        HidD_FreePreparsedData(pp);
                        // ASUSDialHelper: ASUS UsagePage 0xFFC0 Usage 0x0E or Calibration 0xFF00 Usage 0x01.
                        let is_asus = (caps.UsagePage == 0xFFC0 && caps.Usage == 0x0E)
                            || (caps.UsagePage == 0xFF00 && caps.Usage == 0x01);
                        if is_asus {
                            out.push(DialDevice { path, file });
                        }
                    }
                }
            }
        }

        unsafe { SetupDiDestroyDeviceInfoList(dev_info) };
        out
    }

    impl DialDevice {
        pub fn path(&self) -> &str { &self.path }

        fn get_feature(&mut self, subcmd: u8) -> Result<[u8; 32]> {
            let req = feature_packet(CMD_GET, subcmd, 0, 0);
            let h = self.file.as_raw_handle();
            unsafe {
                if !HidD_SetFeature(h, req.as_ptr().cast(), req.len() as u32) {
                    return Err(format!("{}: HidD_SetFeature failed", self.path));
                }
                std::thread::sleep(Duration::from_millis(100));
                let mut resp = [0u8; 32];
                resp[0] = FEATURE_REPORT_ID;
                if !HidD_GetFeature(h, resp.as_mut_ptr().cast(), resp.len() as u32) {
                    return Err(format!("{}: HidD_GetFeature failed", self.path));
                }
                Ok(resp)
            }
        }

        fn set_feature(&mut self, subcmd: u8, p1: u8, p2: u8) -> Result<()> {
            let req = feature_packet(CMD_SET, subcmd, p1, p2);
            let h = self.file.as_raw_handle();
            unsafe {
                if !HidD_SetFeature(h, req.as_ptr().cast(), req.len() as u32) {
                    return Err(format!("{}: HidD_SetFeature failed", self.path));
                }
            }
            Ok(())
        }

        pub fn info(&mut self) -> Result<DialInfo> {
            let mode_raw = self.get_feature(SUB_MODE)?[3];
            let vib_raw = self.get_feature(SUB_VIBRATION).map(|r| r[3] != 0).unwrap_or(false);
            let fw = self.get_feature(SUB_FW).ok().and_then(|r| {
                let s = String::from_utf8_lossy(&r[3..16]).trim_matches('\0').trim().to_string();
                (!s.is_empty()).then_some(s)
            });
            let uuid = self.get_feature(SUB_ID).ok().map(|r| {
                r[3..11].iter().map(|b| format!("{b:02X}")).collect::<String>()
            });
            Ok(DialInfo {
                path: self.path.clone(),
                firmware: fw,
                uuid,
                mode: DialMode::from_raw(mode_raw).unwrap_or(DialMode::CaliContrO),
                vibration: vib_raw,
            })
        }

        pub fn set_mode(&mut self, mode: DialMode) -> Result<()> {
            self.set_feature(SUB_MODE, mode as u8, 0)
        }

        pub fn set_sideband(&mut self, pc: bool) -> Result<()> {
            self.set_feature(SUB_SIDEBAND, u8::from(!pc), 0)
        }

        pub fn set_vibration(&mut self, on: bool) -> Result<()> {
            self.set_feature(SUB_VIBRATION, u8::from(on), 0)
        }

        pub fn read_events_blocking(&mut self) -> Vec<DialEvent> {
            let mut buf = [0u8; 32];
            match self.file.read(&mut buf) {
                Ok(n) => parse_input_report(&buf[..n]),
                Err(_) => Vec::new(),
            }
        }
    }
}

#[cfg(not(any(target_os = "linux", windows)))]
mod platform {
    use super::*;
    pub struct DialDevice;
    pub fn find() -> Vec<DialDevice> { Vec::new() }
    impl DialDevice {
        pub fn path(&self) -> &str { "" }
        pub fn info(&mut self) -> Result<DialInfo> { Err("unsupported OS".into()) }
        pub fn set_mode(&mut self, _: DialMode) -> Result<()> { Err("unsupported OS".into()) }
        pub fn set_sideband(&mut self, _: bool) -> Result<()> { Err("unsupported OS".into()) }
        pub fn set_vibration(&mut self, _: bool) -> Result<()> { Err("unsupported OS".into()) }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn feature_and_input_report_decoding() {
        let pkt = feature_packet(CMD_GET, SUB_MODE, 0, 0);
        assert_eq!(&pkt[..5], &[0x0A, 0xC1, 0x03, 0, 0]);

        // 5-way Up + CW rotary + Shortcut1 button on Report ID 0x0B.
        let events = parse_input_report(&[0x0B, 0x02, 0x01, 0x00, 0x08]);
        assert_eq!(
            events,
            vec![
                DialEvent::OsdOperate(2),
                DialEvent::OsdOperate(4),
                DialEvent::OsdOperate(10),
            ]
        );

        // CCW rotary (-1 = 0xFFFF LE) + Enter.
        let ccw = parse_input_report(&[0x0B, 0x01, 0xFF, 0xFF, 0x00]);
        assert_eq!(ccw, vec![DialEvent::OsdOperate(6), DialEvent::OsdOperate(5)]);
    }
}
