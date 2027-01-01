//! ASUS ProArt CaliContrO MCA02 USB HID Dial (`0b05:1ce0`) protocol & VCP `0x0F`/`0xEB` bridge.

use std::collections::VecDeque;
use std::time::Duration;

use serde::{Deserialize, Serialize};

use crate::device::monitor::Monitor;
use crate::protocol::Result;
use crate::protocol::registry::{MonitorRegistry, UsbKind};
use crate::transport::hid::{self, HidDevice, HidFilter};

const FEATURE_REPORT_ID: u8 = 0x0A;
const CMD_SET: u8 = 0xC0;
const CMD_GET: u8 = 0xC1;
/// What the control interface looks like. The USB ids come from the registry.
const HID_FILTER: HidFilter = HidFilter { vid: 0, pid: 0, usage_pages: &[(0xFFC0, 0x0E), (0xFF00, 0x01)], min_output_len: 0, min_feature_len: 32 };

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum DialMode { MicrosoftRadial = 1, AsusRadial = 2, CaliContrO = 3, Calibration = 4 }

impl DialMode {
    pub fn from_raw(v: u8) -> Option<Self> { match v { 1 => Some(Self::MicrosoftRadial), 2 => Some(Self::AsusRadial), 3 => Some(Self::CaliContrO), 4 => Some(Self::Calibration), _ => None } }
    pub fn parse(s: &str) -> Option<Self> {
        match s.trim().to_ascii_lowercase().as_str() {
            "ms" | "microsoft" | "microsoft-radial" => Some(Self::MicrosoftRadial), "asus" | "asus-radial" => Some(Self::AsusRadial),
            "osd" | "calicontrol" | "calicontro" => Some(Self::CaliContrO), "cal" | "calibration" => Some(Self::Calibration), _ => None,
        }
    }
    pub fn label(self) -> &'static str {
        match self { Self::MicrosoftRadial => "Microsoft Radial", Self::AsusRadial => "ASUS Radial", Self::CaliContrO => "Monitor OSD (CaliContrO)", Self::Calibration => "Calibration" }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct DialInfo { pub path: String, pub firmware: Option<String>, pub uuid: Option<String>, pub mode: DialMode, pub vibration: bool }

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum DialEvent { OsdOperate(u16) }

pub fn parse_input_report(report: &[u8]) -> Vec<DialEvent> {
    let p = if report.first() == Some(&0x0B) && report.len() >= 5 { &report[1..] } else { report };
    if p.len() < 4 { return Vec::new(); }
    let mut evs = Vec::new();
    for (m, op) in [(0x01, 6), (0x02, 2), (0x04, 4), (0x08, 3), (0x10, 5)] { if p[0] & m != 0 { evs.push(DialEvent::OsdOperate(op)); } }
    let rot = i16::from_le_bytes([p[1], p[2]]);
    if rot != 0 { evs.push(DialEvent::OsdOperate(if rot > 0 { 4 } else { 5 })); }
    for (m, op) in [(0x02, 8), (0x04, 11), (0x08, 10), (0x10, 0)] { if p[3] & m != 0 { evs.push(DialEvent::OsdOperate(op)); } }
    evs
}

pub fn feature_packet(cmd: u8, subcmd: u8, p1: u8, p2: u8) -> [u8; 32] {
    let mut buf = [0u8; 32];
    (buf[0], buf[1], buf[2], buf[3], buf[4]) = (FEATURE_REPORT_ID, cmd, subcmd, p1, p2);
    buf
}

pub fn claim_monitor_dial(mon: &mut Monitor) -> Result<()> {
    let vcp = mon.get_vcp(0x0F)?;
    if (vcp.max & 0xFF) != 254 && (vcp.current & 0xFF) != 1 && vcp.max == 0x0101 {
        mon.set_vcp(0x0F, 0x0101)?;
        std::thread::sleep(Duration::from_millis(100));
    }
    Ok(())
}

pub struct DialDevice { dev: HidDevice, queued: VecDeque<DialEvent> }

pub fn find() -> Vec<DialDevice> {
    MonitorRegistry::global().usb_of(UsbKind::Dial).flat_map(|u| hid::enumerate(&HidFilter { vid: u.vid, pid: u.pid, ..HID_FILTER })).filter_map(|dev| {
        #[cfg(target_os = "linux")] let mut dev = dev;
        #[cfg(target_os = "linux")] let _ = dev.set_nonblocking(true);
        let mut d = DialDevice { dev, queued: VecDeque::new() };
        (!(cfg!(target_os = "linux") && d.get_feature(0x03).is_err())).then_some(d)
    }).collect()
}

impl DialDevice {
    pub fn path(&self) -> &str { self.dev.path() }

    fn get_feature(&mut self, subcmd: u8) -> Result<[u8; 32]> {
        self.dev.set_feature(&feature_packet(CMD_GET, subcmd, 0, 0))?;
        std::thread::sleep(Duration::from_millis(if cfg!(windows) { 100 } else { 50 }));
        let mut resp = [0u8; 32];
        resp[0] = FEATURE_REPORT_ID;
        self.dev.get_feature(&mut resp)?;
        Ok(resp)
    }

    pub fn info(&mut self) -> Result<DialInfo> {
        let mode = DialMode::from_raw(self.get_feature(0x03)?[3]).unwrap_or(DialMode::CaliContrO);
        let vibration = self.get_feature(0x05).map(|r| r[3] != 0).unwrap_or(false);
        let firmware = self.get_feature(0x02).ok().and_then(|r| { let s = String::from_utf8_lossy(&r[3..16]).trim_matches('\0').trim().to_string(); (!s.is_empty()).then_some(s) });
        let uuid = self.get_feature(0x01).ok().map(|r| r[3..11].iter().map(|b| format!("{b:02X}")).collect());
        Ok(DialInfo { path: self.path().into(), firmware, uuid, mode, vibration })
    }

    pub fn set_mode(&mut self, mode: DialMode) -> Result<()> { self.dev.set_feature(&feature_packet(CMD_SET, 0x03, mode as u8, 0)) }
    pub fn set_vibration(&mut self, on: bool) -> Result<()> { self.dev.set_feature(&feature_packet(CMD_SET, 0x05, u8::from(on), 0)) }

    pub fn poll_event(&mut self) -> Option<DialEvent> {
        if let Some(ev) = self.queued.pop_front() { return Some(ev); }
        let mut buf = [0u8; 32];
        match self.dev.read_nonblocking(&mut buf) {
            Ok(n) if n > 0 => { self.queued.extend(parse_input_report(&buf[..n])); self.queued.pop_front() }
            _ => None,
        }
    }
}
