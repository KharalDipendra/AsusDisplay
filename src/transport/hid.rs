//! Unified cross-platform USB HID transport (Linux `hidraw` + Windows SetupAPI/overlapped HID).

#[derive(Debug, Clone, Copy, Default)]
pub struct HidFilter { pub vid: u16, pub pid: u16, pub usage_pages: &'static [(u16, u16)], pub min_output_len: u16, pub min_feature_len: u16 }
impl HidFilter {
    pub const fn by_vid_pid(vid: u16, pid: u16) -> Self { Self { vid, pid, usage_pages: &[], min_output_len: 0, min_feature_len: 0 } }
}

pub fn matches_caps(f: &HidFilter, page: u16, usage: u16, out_len: u16, feat_len: u16) -> bool {
    (f.min_output_len == 0 || out_len >= f.min_output_len) && (f.min_feature_len == 0 || feat_len >= f.min_feature_len)
        && (f.usage_pages.is_empty() || f.usage_pages.iter().any(|&(p, u)| p == page && (u == 0 || u == usage)))
}

pub fn parse_hidraw_uevent(text: &str, vid: u16, pid: u16) -> Option<Option<String>> {
    let ok = text.lines().any(|l| {
        let Some(id) = l.strip_prefix("HID_ID=") else { return false };
        let mut p = id.trim().split(':');
        matches!((p.next(), p.next(), p.next()), (_, Some(v), Some(q)) if u32::from_str_radix(v, 16).ok() == Some(u32::from(vid)) && u32::from_str_radix(q, 16).ok() == Some(u32::from(pid)))
    });
    ok.then(|| text.lines().find_map(|l| l.strip_prefix("HID_UNIQ=")).map(|s| s.trim().to_string()).filter(|s| !s.is_empty()))
}

pub use os::HidDevice;
pub fn enumerate(filter: &HidFilter) -> Vec<HidDevice> { os::enumerate(filter) }

#[cfg(target_os = "linux")]
mod os {
    use std::fs::{self, File, OpenOptions};
    use std::io::{ErrorKind, Read, Write};
    use std::os::fd::AsRawFd;
    use std::path::PathBuf;
    use std::time::Duration;
    use super::{HidFilter, parse_hidraw_uevent};
    use crate::protocol::Result;

    pub struct HidDevice { path: String, serial: Option<String>, file: File }
    const fn hid_ioc(nr: u32, size: u32) -> libc::c_ulong { ((3u32 << 30) | (size << 16) | (0x48u32 << 8) | nr) as libc::c_ulong }

    pub fn enumerate(filter: &HidFilter) -> Vec<HidDevice> {
        fs::read_dir("/sys/class/hidraw").into_iter().flatten().flatten().filter_map(|e| {
            let serial = parse_hidraw_uevent(&fs::read_to_string(e.path().join("device/uevent")).ok()?, filter.vid, filter.pid)?;
            let dev = PathBuf::from("/dev").join(e.file_name());
            Some(HidDevice { path: dev.to_string_lossy().into_owned(), serial, file: OpenOptions::new().read(true).write(true).open(&dev).ok()? })
        }).collect()
    }

    impl HidDevice {
        pub fn path(&self) -> &str { &self.path }
        pub fn serial(&self) -> Option<&str> { self.serial.as_deref() }
        pub fn usage_page(&self) -> u16 { 0 }
        pub fn usage(&self) -> u16 { 0 }

        pub fn set_nonblocking(&mut self, nb: bool) -> Result<()> {
            let fd = self.file.as_raw_fd();
            unsafe {
                let flags = libc::fcntl(fd, libc::F_GETFL);
                if flags < 0 { return Err(format!("{}: fcntl(F_GETFL): {}", self.path, std::io::Error::last_os_error())); }
                let next = if nb { flags | libc::O_NONBLOCK } else { flags & !libc::O_NONBLOCK };
                if libc::fcntl(fd, libc::F_SETFL, next) < 0 { return Err(format!("{}: fcntl(F_SETFL): {}", self.path, std::io::Error::last_os_error())); }
            }
            Ok(())
        }
        pub fn write_report(&mut self, r: &[u8]) -> Result<()> { self.file.write_all(r).map_err(|e| format!("{}: {e}", self.path)) }
        pub fn set_output_report(&mut self, r: &[u8]) -> Result<()> { self.write_report(r) }
        pub fn flush_input(&mut self) { let mut s = [0u8; 65]; for _ in 0..32 { if !matches!(self.poll_read(&mut s, 0), Ok(n) if n > 0) { break; } } }

        fn poll_read(&mut self, buf: &mut [u8], timeout_ms: i32) -> Result<usize> {
            let mut pfd = libc::pollfd { fd: self.file.as_raw_fd(), events: libc::POLLIN, revents: 0 };
            loop {
                let rc = unsafe { libc::poll(&mut pfd, 1, timeout_ms) };
                if rc < 0 { let e = std::io::Error::last_os_error(); if e.kind() == ErrorKind::Interrupted { continue; } return Err(format!("{}: poll: {e}", self.path)); }
                if rc == 0 { return Ok(0); }
                if pfd.revents & (libc::POLLERR | libc::POLLHUP | libc::POLLNVAL) != 0 { return Err(format!("{}: HID device disconnected", self.path)); }
                return match self.file.read(buf) { Ok(n) => Ok(n), Err(e) if e.kind() == ErrorKind::WouldBlock => Ok(0), Err(e) => Err(format!("{}: read: {e}", self.path)) };
            }
        }
        pub fn read_report_timeout(&mut self, buf: &mut [u8], t: Duration) -> Result<usize> {
            let n = self.poll_read(buf, t.as_millis().min(i32::MAX as u128) as i32)?;
            if n == 0 { Err(format!("{}: HID read timed out", self.path)) } else { Ok(n) }
        }
        pub fn read_exact_timeout(&mut self, buf: &mut [u8], t: Duration) -> Result<()> {
            let n = self.read_report_timeout(buf, t)?;
            if n < buf.len() { Err(format!("{}: short HID read ({n}/{} bytes)", self.path, buf.len())) } else { Ok(()) }
        }
        pub fn read_nonblocking(&mut self, buf: &mut [u8]) -> Result<usize> { self.poll_read(buf, 0) }
        pub fn set_feature(&mut self, r: &[u8]) -> Result<()> {
            if r.is_empty() || r.len() > 4096 { return Err("invalid HID feature report length".into()); }
            let mut buf = r.to_vec();
            if unsafe { libc::ioctl(self.file.as_raw_fd(), hid_ioc(0x06, buf.len() as u32) as _, buf.as_mut_ptr()) } < 0 { return Err(format!("{}: HIDIOCSFEATURE failed: {}", self.path, std::io::Error::last_os_error())); }
            Ok(())
        }
        pub fn get_feature(&mut self, r: &mut [u8]) -> Result<()> {
            if r.is_empty() || r.len() > 4096 { return Err("invalid HID feature report length".into()); }
            if unsafe { libc::ioctl(self.file.as_raw_fd(), hid_ioc(0x07, r.len() as u32) as _, r.as_mut_ptr()) } < 0 { return Err(format!("{}: HIDIOCGFEATURE failed: {}", self.path, std::io::Error::last_os_error())); }
            Ok(())
        }
    }
}

#[cfg(windows)]
mod os {
    use std::ffi::c_void;
    use std::fs::{File, OpenOptions};
    use std::mem::{offset_of, size_of, zeroed};
    use std::os::windows::{fs::OpenOptionsExt, io::AsRawHandle};
    use std::ptr::{null, null_mut};
    use std::time::Duration;
    use windows_sys::Win32::Devices::DeviceAndDriverInstallation::*;
    use windows_sys::Win32::Devices::HumanInterfaceDevice::*;
    use windows_sys::Win32::Foundation::{CloseHandle, ERROR_IO_PENDING, GetLastError, HANDLE, WAIT_OBJECT_0, WAIT_TIMEOUT};
    use super::{HidFilter, matches_caps};
    use crate::platform::win::from_wide;
    use crate::protocol::Result;

    #[repr(C)] struct Overlapped { internal: usize, internal_high: usize, offset: u32, offset_high: u32, h_event: HANDLE }
    #[link(name = "kernel32")]
    unsafe extern "system" {
        fn CreateEventW(a: *const c_void, mr: i32, init: i32, n: *const u16) -> HANDLE;
        fn WaitForSingleObject(h: HANDLE, ms: u32) -> u32;
        fn ReadFile(h: HANDLE, buf: *mut u8, len: u32, rd: *mut u32, ov: *mut Overlapped) -> i32;
        fn WriteFile(h: HANDLE, buf: *const u8, len: u32, wr: *mut u32, ov: *mut Overlapped) -> i32;
        fn GetOverlappedResult(h: HANDLE, ov: *const Overlapped, tr: *mut u32, wait: i32) -> i32;
        fn CancelIoEx(h: HANDLE, ov: *const Overlapped) -> i32;
    }

    struct DevInfoGuard(HDEVINFO);
    impl Drop for DevInfoGuard { fn drop(&mut self) { unsafe { SetupDiDestroyDeviceInfoList(self.0) }; } }
    struct EventGuard(HANDLE);
    impl Drop for EventGuard { fn drop(&mut self) { if !self.0.is_null() { unsafe { CloseHandle(self.0) }; } } }

    pub struct HidDevice { path: String, serial: Option<String>, usage_page: u16, usage: u16, file: File }

    pub fn enumerate(filter: &HidFilter) -> Vec<HidDevice> {
        let mut guid = unsafe { zeroed() };
        unsafe { HidD_GetHidGuid(&mut guid) };
        let dev_info = unsafe { SetupDiGetClassDevsW(&guid, null(), null_mut(), DIGCF_PRESENT | DIGCF_DEVICEINTERFACE) };
        if dev_info == -1 || dev_info == 0 { return Vec::new(); }
        let _guard = DevInfoGuard(dev_info);
        let want = format!("vid_{:04x}&pid_{:04x}", filter.vid, filter.pid);
        let (hdr_sz, path_off) = (size_of::<SP_DEVICE_INTERFACE_DETAIL_DATA_W>(), offset_of!(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath));
        let (mut out, mut idx) = (Vec::new(), 0u32);
        loop {
            let mut iface: SP_DEVICE_INTERFACE_DATA = unsafe { zeroed() };
            iface.cbSize = size_of::<SP_DEVICE_INTERFACE_DATA>() as u32;
            if unsafe { SetupDiEnumDeviceInterfaces(dev_info, null(), &guid, idx, &mut iface) } == 0 { break; }
            idx += 1;
            let mut req = 0u32;
            unsafe { SetupDiGetDeviceInterfaceDetailW(dev_info, &iface, null_mut(), 0, &mut req, null_mut()); }
            if (req as usize) < hdr_sz || (req as usize) <= path_off { continue; }
            let mut buf = vec![0u32; (req as usize).div_ceil(4)];
            let detail = buf.as_mut_ptr().cast::<SP_DEVICE_INTERFACE_DETAIL_DATA_W>();
            let path = unsafe {
                (*detail).cbSize = hdr_sz as u32;
                if SetupDiGetDeviceInterfaceDetailW(dev_info, &iface, detail, req, null_mut(), null_mut()) == 0 { continue; }
                from_wide(std::slice::from_raw_parts(buf.as_ptr().cast::<u8>().add(path_off).cast::<u16>(), ((req as usize) - path_off) / 2))
            };
            if !path.to_ascii_lowercase().contains(&want) { continue; }
            let Ok(file) = OpenOptions::new().read(true).write(true).share_mode(3).custom_flags(0x4000_0000).open(&path) else { continue };
            let h = file.as_raw_handle();
            let mut attrs: HIDD_ATTRIBUTES = unsafe { zeroed() };
            attrs.Size = size_of::<HIDD_ATTRIBUTES>() as u32;
            if unsafe { !HidD_GetAttributes(h, &mut attrs) } || attrs.VendorID != filter.vid || attrs.ProductID != filter.pid { continue; }
            let (mut pp, mut caps) = (0isize, unsafe { zeroed::<HIDP_CAPS>() });
            let got = unsafe { HidD_GetPreparsedData(h, &mut pp) && { let ok = HidP_GetCaps(pp, &mut caps) >= 0; HidD_FreePreparsedData(pp); ok } };
            if !got || !matches_caps(filter, caps.UsagePage, caps.Usage, caps.OutputReportByteLength, caps.FeatureReportByteLength) { continue; }
            let mut sn = [0u16; 128];
            let serial = unsafe { HidD_GetSerialNumberString(h, sn.as_mut_ptr().cast(), 256).then(|| from_wide(&sn).trim().to_string()).filter(|s| !s.is_empty()) };
            out.push(HidDevice { path, serial, usage_page: caps.UsagePage, usage: caps.Usage, file });
        }
        out
    }

    impl HidDevice {
        pub fn path(&self) -> &str { &self.path }
        pub fn serial(&self) -> Option<&str> { self.serial.as_deref() }
        pub fn usage_page(&self) -> u16 { self.usage_page }
        pub fn usage(&self) -> u16 { self.usage }
        fn make_ov(&self) -> Result<(EventGuard, Overlapped)> {
            let ev = unsafe { CreateEventW(null(), 1, 0, null()) };
            if ev.is_null() { return Err(format!("{}: CreateEventW failed: {}", self.path, std::io::Error::last_os_error())); }
            Ok((EventGuard(ev), Overlapped { internal: 0, internal_high: 0, offset: 0, offset_high: 0, h_event: ev }))
        }
        fn finish_ov(&self, ov: &Overlapped, ms: u32, zero_on_timeout: bool) -> Result<usize> {
            let (h, mut n) = (self.file.as_raw_handle(), 0u32);
            unsafe {
                match WaitForSingleObject(ov.h_event, ms) {
                    WAIT_OBJECT_0 => if GetOverlappedResult(h, ov, &mut n, 1) != 0 { Ok(n as usize) } else { Err(format!("{}: overlapped I/O failed: {}", self.path, std::io::Error::last_os_error())) },
                    WAIT_TIMEOUT => { let _ = CancelIoEx(h, ov); if GetOverlappedResult(h, ov, &mut n, 1) != 0 && n > 0 { Ok(n as usize) } else if zero_on_timeout { Ok(0) } else { Err(format!("{}: HID I/O timed out", self.path)) } }
                    _ => { let _ = CancelIoEx(h, ov); let _ = GetOverlappedResult(h, ov, &mut n, 1); Err(format!("{}: WaitForSingleObject failed", self.path)) }
                }
            }
        }
        pub fn write_report(&mut self, r: &[u8]) -> Result<()> {
            let (_ev, mut ov) = self.make_ov()?;
            let mut w = 0u32;
            if unsafe { WriteFile(self.file.as_raw_handle(), r.as_ptr(), r.len() as u32, &mut w, &mut ov) } != 0 { return Ok(()); }
            if unsafe { GetLastError() } != ERROR_IO_PENDING { return Err(format!("{}: WriteFile failed: {}", self.path, std::io::Error::last_os_error())); }
            let n = self.finish_ov(&ov, 1000, false)?;
            if n < r.len() { Err(format!("{}: short HID write ({n}/{} bytes)", self.path, r.len())) } else { Ok(()) }
        }
        pub fn set_output_report(&mut self, r: &[u8]) -> Result<()> {
            if unsafe { HidD_SetOutputReport(self.file.as_raw_handle(), r.as_ptr().cast(), r.len() as u32) } { Ok(()) } else { Err(format!("{}: HidD_SetOutputReport failed", self.path)) }
        }
        pub fn flush_input(&mut self) { unsafe { HidD_FlushQueue(self.file.as_raw_handle()) }; }
        fn read_inner(&mut self, buf: &mut [u8], ms: u32, nb: bool) -> Result<usize> {
            let (_ev, mut ov) = self.make_ov()?;
            let mut rd = 0u32;
            if unsafe { ReadFile(self.file.as_raw_handle(), buf.as_mut_ptr(), buf.len() as u32, &mut rd, &mut ov) } != 0 { return Ok(rd as usize); }
            if unsafe { GetLastError() } != ERROR_IO_PENDING { return Err(format!("{}: ReadFile failed: {}", self.path, std::io::Error::last_os_error())); }
            self.finish_ov(&ov, ms, nb)
        }
        pub fn read_report_timeout(&mut self, buf: &mut [u8], t: Duration) -> Result<usize> { self.read_inner(buf, t.as_millis().min(u32::MAX as u128 - 1) as u32, false) }
        pub fn read_exact_timeout(&mut self, buf: &mut [u8], t: Duration) -> Result<()> {
            let n = self.read_report_timeout(buf, t)?;
            if n < buf.len() { Err(format!("{}: short HID read ({n}/{} bytes)", self.path, buf.len())) } else { Ok(()) }
        }
        pub fn read_nonblocking(&mut self, buf: &mut [u8]) -> Result<usize> { self.read_inner(buf, 0, true) }
        pub fn set_feature(&mut self, r: &[u8]) -> Result<()> {
            if unsafe { HidD_SetFeature(self.file.as_raw_handle(), r.as_ptr().cast(), r.len() as u32) } { Ok(()) } else { Err(format!("{}: HidD_SetFeature failed", self.path)) }
        }
        pub fn get_feature(&mut self, r: &mut [u8]) -> Result<()> {
            if unsafe { HidD_GetFeature(self.file.as_raw_handle(), r.as_mut_ptr().cast(), r.len() as u32) } { Ok(()) } else { Err(format!("{}: HidD_GetFeature failed", self.path)) }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn uevent_and_caps_filtering() {
        let u = "HID_ID=0003:00000B05:00001AC8\nHID_UNIQ=SN1\n";
        assert_eq!((parse_hidraw_uevent(u, 0x0B05, 0x1AC8), parse_hidraw_uevent(u, 0x0B05, 0x1CE0)), (Some(Some("SN1".into())), None));
        let f = HidFilter { vid: 0x0B05, pid: 0x1CE0, usage_pages: &[(0xFFC0, 0x0E)], min_output_len: 0, min_feature_len: 32 };
        assert!(matches_caps(&f, 0xFFC0, 0x0E, 0, 32) && !matches_caps(&f, 0x0001, 0x02, 0, 32) && !matches_caps(&f, 0xFFC0, 0x0E, 0, 8));
    }
}
