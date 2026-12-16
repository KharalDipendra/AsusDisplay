//! DDC/CI over Windows `dxva2`, using `QueryDisplayConfig` and registry EDID lookup.

use std::collections::HashMap;
use std::mem::{size_of_val, zeroed};
use std::ptr::null_mut;
use std::thread::sleep;
use std::time::{Duration, Instant};

use windows_sys::Win32::Devices::Display::*;
use windows_sys::Win32::Foundation::{GetLastError, HANDLE};
use windows_sys::Win32::System::Registry::{HKEY_LOCAL_MACHINE, RRF_RT_REG_BINARY, RegGetValueW};

use crate::platform::win::{active_display_paths, enum_hmonitors, from_wide, monitor_info, wide};
use crate::protocol::edid::Edid;
use crate::protocol::{Result, Vcp, sanitize_sleep_multiplier};
use crate::transport::{Ddc, DiscoveredDisplay, Options};

const ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED: u32 = 0xC026_2584;

pub fn enumerate(options: &Options) -> Vec<DiscoveredDisplay> {
    let (names, mult, mut out) = (display_names(), sanitize_sleep_multiplier(options.sleep_multiplier), Vec::new());
    for hm in enum_hmonitors() {
        // SAFETY: `hm` came from `enum_hmonitors()`.
        let Some(info) = (unsafe { monitor_info(hm) }) else { continue };
        let gdi = from_wide(&info.szDevice);
        // SAFETY: `hm` came from EnumDisplayMonitors; physical monitor array sized from Win32 count.
        unsafe {
            let mut count = 0u32;
            if GetNumberOfPhysicalMonitorsFromHMONITOR(hm, &mut count) == 0 || count == 0 { continue; }
            let mut physical = vec![zeroed::<PHYSICAL_MONITOR>(); count as usize];
            if GetPhysicalMonitorsFromHMONITOR(hm, count, physical.as_mut_ptr()) == 0 { continue; }
            let (friendly, edid) = names.get(&gdi).cloned().unwrap_or_default();
            for (i, p) in physical.iter().enumerate() {
                let id = if count > 1 { format!("{gdi}#{i}") } else { gdi.clone() };
                if options.verbose {
                    let n = edid.as_ref().and_then(|e| e.name.as_deref()).or(friendly.as_deref()).unwrap_or("unknown");
                    eprintln!("{id}: {n} (sleep_mult={mult:.2})");
                }
                out.push(DiscoveredDisplay {
                    ddc: Box::new(Dxva { handle: p.hPhysicalMonitor, idle_since: None, mult }),
                    id, connector: None, edid: edid.clone(), os_name: friendly.clone(),
                });
            }
        }
    }
    out
}

fn display_names() -> HashMap<String, (Option<String>, Option<Edid>)> {
    active_display_paths().into_iter().filter_map(|a| {
        // SAFETY: POD target-name struct sized per Win32 DisplayConfig docs.
        unsafe {
            let mut t: DISPLAYCONFIG_TARGET_DEVICE_NAME = zeroed();
            t.header.r#type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            t.header.size = size_of_val(&t) as u32;
            t.header.adapterId = a.path.targetInfo.adapterId;
            t.header.id = a.path.targetInfo.id;
            (DisplayConfigGetDeviceInfo(&mut t.header) == 0).then(|| {
                let friendly = Some(from_wide(&t.monitorFriendlyDeviceName)).filter(|n| !n.is_empty());
                (a.gdi_name, (friendly, registry_edid(&from_wide(&t.monitorDevicePath))))
            })
        }
    }).collect()
}

fn registry_edid(device_path: &str) -> Option<Edid> {
    let mut parts = device_path.split('#').skip(1);
    let key = format!(r"SYSTEM\CurrentControlSet\Enum\DISPLAY\{}\{}\Device Parameters", parts.next()?, parts.next()?);
    let (mut data, mut size) = ([0u8; 512], 512u32);
    // SAFETY: NUL-terminated wide strings; `size` bounds `data`.
    let rc = unsafe { RegGetValueW(HKEY_LOCAL_MACHINE, wide(&key).as_ptr(), wide("EDID").as_ptr(), RRF_RT_REG_BINARY, null_mut(), data.as_mut_ptr().cast(), &mut size) };
    (rc == 0).then(|| Edid::parse(&data[..size as usize])).flatten()
}

fn last_error() -> String { std::io::Error::from_raw_os_error(unsafe { GetLastError() } as i32).to_string() }

struct Dxva { handle: HANDLE, idle_since: Option<Instant>, mult: f64 }
// SAFETY: opaque dxva2 token safe to move across threads; `&mut self` serializes calls.
unsafe impl Send for Dxva {}

impl Dxva {
    fn call(&mut self, api: impl FnOnce(HANDLE) -> i32) -> bool {
        if let Some(since) = self.idle_since {
            let wait = Duration::from_secs_f64(0.050 * self.mult).saturating_sub(since.elapsed());
            if !wait.is_zero() { sleep(wait); }
        }
        let ok = api(self.handle) != 0;
        self.idle_since = Some(Instant::now());
        ok
    }
}

impl Ddc for Dxva {
    fn get(&mut self, code: u8) -> Result<Vcp> {
        let mut err = String::new();
        for _ in 0..3 {
            let (mut kind, mut cur, mut max) = (0, 0, 0);
            if self.call(|h| unsafe { GetVCPFeatureAndVCPFeatureReply(h, code, &mut kind, &mut cur, &mut max) }) {
                return Ok(Vcp { current: cur as u16, max: max as u16 });
            }
            if unsafe { GetLastError() } == ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED {
                return Err("not supported by the monitor".into());
            }
            err = last_error();
        }
        Err(err)
    }

    fn set(&mut self, code: u8, value: u16) -> Result<()> {
        if self.call(|h| unsafe { SetVCPFeature(h, code, value.into()) }) { Ok(()) } else { Err(last_error()) }
    }

    fn capabilities(&mut self) -> Result<String> {
        let mut len = 0u32;
        if !self.call(|h| unsafe { GetCapabilitiesStringLength(h, &mut len) }) { return Err(last_error()); }
        let mut buf = vec![0u8; len as usize];
        if !self.call(|h| unsafe { CapabilitiesRequestAndCapabilitiesReply(h, buf.as_mut_ptr(), len) }) { return Err(last_error()); }
        Ok(String::from_utf8_lossy(&buf).trim_end_matches('\0').to_string())
    }
}

impl Drop for Dxva {
    fn drop(&mut self) { unsafe { DestroyPhysicalMonitor(self.handle) }; }
}
