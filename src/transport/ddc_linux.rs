//! DDC/CI over `/dev/i2c-N` (Linux `i2c-dev`) plus OS-independent DRM/adapter bus selection.

use std::collections::BTreeMap;
use crate::protocol::edid::Edid;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DrmConnector { pub sysfs_name: String, pub connector: String, pub connected: bool, pub aux_bus: Option<u32>, pub ddc_bus: Option<u32>, pub edid: Option<Edid> }
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct I2cAdapter { pub bus: u32, pub name: String }
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SelectedBus { pub bus: u32, pub connector: Option<String>, pub edid: Option<Edid> }

pub fn parse_bus(name: &str) -> Option<u32> { name.strip_prefix("i2c-")?.parse().ok() }
pub fn is_internal_connector(c: &str) -> bool {
    let b = c.as_bytes();
    b.get(..3).is_some_and(|p| p.eq_ignore_ascii_case(b"edp") || p.eq_ignore_ascii_case(b"dsi")) || b.get(..4).is_some_and(|p| p.eq_ignore_ascii_case(b"lvds"))
}
pub fn is_gpu_adapter(name: &str) -> bool {
    let h = name.as_bytes();
    let has = |n: &[u8]| h.len() >= n.len() && h.windows(n.len()).any(|w| w.eq_ignore_ascii_case(n));
    const DENY: [&[u8]; 6] = [b"smbus", b"i801", b"piix4", b"designware", b"synopsys", b"spd"];
    const ALLOW: [&[u8]; 9] = [b"nvidia", b"amdgpu", b"radeon", b"i915", b"gmbus", b"nouveau", b"aux", b"dpmst", b"dpddc"];
    !DENY.iter().any(|d| has(d)) && ALLOW.iter().any(|a| has(a))
}

pub fn select_buses(connectors: &[DrmConnector], adapters: &[I2cAdapter], explicit_bus: Option<u32>) -> Vec<SelectedBus> {
    if let Some(bus) = explicit_bus { return vec![SelectedBus { bus, connector: None, edid: None }]; }
    let (mut selected, mut claimed) = (BTreeMap::new(), Vec::new());
    for c in connectors.iter().filter(|c| c.connected) {
        if is_internal_connector(&c.connector) { claimed.extend(c.aux_bus); claimed.extend(c.ddc_bus); continue; }
        let Some(bus) = c.aux_bus.or(c.ddc_bus) else { continue };
        claimed.extend(c.ddc_bus);
        selected.insert(bus, (Some(c.connector.clone()), c.edid.clone()));
    }
    for ad in adapters {
        if !selected.contains_key(&ad.bus) && !claimed.contains(&ad.bus) && is_gpu_adapter(&ad.name) { selected.insert(ad.bus, (None, None)); }
    }
    selected.into_iter().map(|(bus, (connector, edid))| SelectedBus { bus, connector, edid }).collect()
}

#[cfg(target_os = "linux")]
mod linux_io {
    use std::fs::{self, File, OpenOptions};
    use std::io::{ErrorKind, Read, Write};
    use std::os::fd::AsRawFd;
    use std::path::{Path, PathBuf};
    use std::thread::sleep;
    use std::time::{Duration, Instant};
    use super::{DrmConnector, I2cAdapter, is_internal_connector, parse_bus, select_buses};
    use crate::protocol::ddc_wire::{CAPS_REPLY_LEN, DDC_ADDRESS, EDID_ADDRESS, Reply, VCP_REPLY_LEN, build_caps_req, build_get_vcp, build_set_vcp, parse_caps_fragment, parse_vcp_reply};
    use crate::protocol::edid::Edid;
    use crate::protocol::{Result, Vcp, sanitize_sleep_multiplier};
    use crate::transport::{Ddc, DiscoveredDisplay, Options};

    const I2C_SLAVE: libc::c_ulong = 0x0703;
    const ATTEMPTS: usize = 4;

    fn children(d: &Path) -> impl Iterator<Item = PathBuf> { fs::read_dir(d).into_iter().flatten().flatten().map(|e| e.path()) }
    fn name_of(p: &Path) -> String { p.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default() }
    fn read_text(p: &Path) -> String { fs::read_to_string(p).map(|s| s.trim().to_string()).unwrap_or_default() }

    fn scan_drm_connectors(verbose: bool) -> Vec<DrmConnector> {
        children(Path::new("/sys/class/drm")).filter_map(|conn| {
            let sysfs = name_of(&conn);
            let (_, connector) = sysfs.split_once('-')?;
            if !sysfs.starts_with("card") || read_text(&conn.join("status")) != "connected" { return None; }
            let aux_bus = children(&conn).find_map(|c| parse_bus(&name_of(&c)));
            let ddc_bus = fs::canonicalize(conn.join("ddc")).ok().and_then(|t| parse_bus(&name_of(&t)));
            if verbose {
                if is_internal_connector(connector) { eprintln!("{sysfs}: internal panel, skipping"); }
                else if let Some(b) = aux_bus.or(ddc_bus) { eprintln!("{sysfs}: i2c-{b}"); }
                else { eprintln!("{sysfs}: connected, but no I2C bus"); }
            }
            let edid = (!is_internal_connector(connector)).then(|| fs::read(conn.join("edid")).ok().and_then(|d| Edid::parse(&d))).flatten();
            Some(DrmConnector { sysfs_name: sysfs, connector: connector.into(), connected: true, aux_bus, ddc_bus, edid })
        }).collect()
    }
    fn scan_i2c_adapters() -> Vec<I2cAdapter> {
        children(Path::new("/sys/class/i2c-dev")).filter_map(|d| Some(I2cAdapter { bus: parse_bus(&name_of(&d))?, name: read_text(&d.join("name")) })).collect()
    }

    pub fn enumerate(options: &Options) -> Vec<DiscoveredDisplay> {
        let selected = if options.bus.is_some() { select_buses(&[], &[], options.bus) } else {
            let (conns, ads) = (scan_drm_connectors(options.verbose), scan_i2c_adapters());
            let list = select_buses(&conns, &ads, None);
            if options.verbose {
                for it in &list { if it.connector.is_none() && let Some(ad) = ads.iter().find(|a| a.bus == it.bus) { eprintln!("i2c-{} ({}): probing", ad.bus, ad.name); } }
            }
            list
        };
        let mult = sanitize_sleep_multiplier(options.sleep_multiplier);
        selected.into_iter().filter_map(|item| {
            let mut ddc = I2c { path: format!("/dev/i2c-{}", item.bus), file: None, address: None, mult, next_ready: None };
            let edid = item.edid.or_else(|| { let mut d = [0u8; 128]; ddc.transfer(EDID_ADDRESS, &[0], &mut d, 0).ok().and_then(|()| Edid::parse(&d)) });
            (edid.is_some() || options.bus.is_some()).then(|| DiscoveredDisplay { ddc: Box::new(ddc), id: format!("/dev/i2c-{}", item.bus), connector: item.connector, edid, os_name: None })
        }).collect()
    }

    pub fn discovery_hint() -> Option<String> {
        let appimg = std::env::var_os("APPIMAGE").is_some_and(|v| !v.is_empty());
        let ads = scan_i2c_adapters();
        if ads.is_empty() {
            return Some(if appimg { "The i2c-dev kernel module isn't loaded. Run the AppImage once with '--setup-udev' (or 'sudo modprobe i2c-dev'), then rescan." } else { "The i2c-dev kernel module isn't loaded. Run 'sudo modprobe i2c-dev' (or install the .deb / run ./install.sh), then rescan." }.into());
        }
        let (mut opened, mut perm, mut missing) = (false, false, false);
        for item in select_buses(&scan_drm_connectors(false), &ads, None) {
            match OpenOptions::new().read(true).write(true).open(format!("/dev/i2c-{}", item.bus)) {
                Ok(_) => opened = true,
                Err(e) if e.kind() == ErrorKind::PermissionDenied => perm = true,
                Err(e) if e.kind() == ErrorKind::NotFound => missing = true,
                Err(_) => {}
            }
        }
        if !opened && perm {
            Some(if appimg { "Permission denied opening /dev/i2c-*. Run the AppImage once in a terminal with '--setup-udev' to install the udev rule, then rescan." } else { "Permission denied opening /dev/i2c-*. Install the udev rule (reinstall the .deb or run ./install.sh), then rescan." }.into())
        } else if !opened && missing {
            Some("The i2c-dev device nodes (/dev/i2c-*) are missing. Run 'sudo modprobe i2c-dev', then rescan.".into())
        } else { None }
    }

    struct I2c { path: String, file: Option<File>, address: Option<u16>, mult: f64, next_ready: Option<Instant> }
    impl I2c {
        #[inline] fn delay(&self, ms: u64) -> Duration { Duration::from_secs_f64(ms as f64 * self.mult / 1000.0) }
        fn defer(&mut self, ms: u64) { self.next_ready = Some(Instant::now() + self.delay(ms)); }
        fn transfer(&mut self, addr: u16, req: &[u8], reply: &mut [u8], delay_ms: u64) -> Result<()> {
            if let Some(dl) = self.next_ready.take() { let w = dl.saturating_duration_since(Instant::now()); if !w.is_zero() { sleep(w); } }
            if self.file.is_none() {
                let f = OpenOptions::new().read(true).write(true).open(&self.path).map_err(|e| format!("{}: {e}{}", self.path, if e.kind() == ErrorKind::PermissionDenied { " (install the udev rule, see README)" } else { "" }))?;
                self.file = Some(f);
                self.address = None;
            }
            let file = self.file.as_mut().expect("opened above");
            if self.address != Some(addr) {
                if unsafe { libc::ioctl(file.as_raw_fd(), I2C_SLAVE as _, libc::c_ulong::from(addr)) } < 0 {
                    let err = std::io::Error::last_os_error();
                    return Err(format!("{}: select 0x{addr:02X}: {err}{}", self.path, if err.raw_os_error() == Some(libc::EBUSY) { " (bus busy: another DDC tool or the ddcci kernel driver is using it)" } else { "" }));
                }
                self.address = Some(addr);
            }
            file.write_all(req).map_err(|e| format!("{}: write: {e}", self.path))?;
            if reply.is_empty() { return Ok(()); }
            if delay_ms > 0 { sleep(self.delay(delay_ms)); }
            self.file.as_mut().expect("opened above").read_exact(reply).map_err(|e| format!("{}: read: {e}", self.path))
        }
    }

    impl Ddc for I2c {
        fn get(&mut self, code: u8) -> Result<Vcp> {
            let (req, mut reply, mut err) = (build_get_vcp(code), [0u8; VCP_REPLY_LEN], String::new());
            for attempt in 0..ATTEMPTS {
                if attempt > 0 { sleep(self.delay(50)); }
                match self.transfer(DDC_ADDRESS, &req, &mut reply, 40) {
                    Ok(()) => match parse_vcp_reply(&reply, code) {
                        Reply::Ok(v) => return Ok(v),
                        Reply::Unsupported => return Err("not supported by the monitor".into()),
                        Reply::Retry => err = format!("{}: no valid DDC/CI reply ({reply:02X?})", self.path),
                    },
                    Err(e) => err = e,
                }
            }
            Err(err)
        }
        fn set(&mut self, code: u8, value: u16) -> Result<()> { let res = self.transfer(DDC_ADDRESS, &build_set_vcp(code, value), &mut [], 0); self.defer(50); res }
        fn capabilities(&mut self) -> Result<String> {
            let (mut caps, mut reply) = (Vec::with_capacity(512), [0u8; CAPS_REPLY_LEN]);
            while caps.len() < 4096 {
                let (off, mut err, mut done, mut got) = (caps.len() as u16, String::new(), false, false);
                let req = build_caps_req(off);
                for attempt in 0..ATTEMPTS {
                    if attempt > 0 { sleep(self.delay(50)); }
                    match self.transfer(DDC_ADDRESS, &req, &mut reply, 40) {
                        Ok(()) => match parse_caps_fragment(&reply, off) {
                            Reply::Ok(f) => { if f.is_empty() { done = true; } else { caps.extend_from_slice(f); self.defer(50); } got = true; break; }
                            Reply::Unsupported => return Err("not supported by the monitor".into()),
                            Reply::Retry => err = format!("{}: no valid DDC/CI reply ({reply:02X?})", self.path),
                        },
                        Err(e) => err = e,
                    }
                }
                if !got { return Err(err); }
                if done { break; }
            }
            Ok(String::from_utf8_lossy(&caps).trim_end_matches(['\0', ' ']).to_string())
        }
    }
}
#[cfg(target_os = "linux")] pub use linux_io::{discovery_hint, enumerate};
