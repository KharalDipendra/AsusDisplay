//! Gamepad EZ-OSD navigation (XInput on Windows, `/dev/input/js*` on Linux).

use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use async_channel::Sender;

use crate::system::tray::TrayAction;

pub struct GamepadManager { action_tx: Sender<TrayAction>, running: Arc<AtomicBool>, join: Option<JoinHandle<()>> }

impl GamepadManager {
    pub fn new(enabled: bool, action_tx: Sender<TrayAction>) -> Self {
        let mut mgr = Self { action_tx, running: Arc::new(AtomicBool::new(false)), join: None };
        if enabled { mgr.start(); }
        mgr
    }
    pub fn set_enabled(&mut self, enabled: bool) {
        if enabled && self.join.is_none() { self.start(); } else if !enabled && self.join.is_some() { self.stop(); }
    }
    fn start(&mut self) {
        self.running.store(true, Ordering::Release);
        let (running, tx) = (Arc::clone(&self.running), self.action_tx.clone());
        self.join = thread::Builder::new().name("asusdisplay-gamepad".into()).spawn(move || platform::run_loop(running, tx)).ok();
    }
    pub fn stop(&mut self) {
        self.running.store(false, Ordering::Release);
        if let Some(j) = self.join.take() { let _ = j.join(); }
    }
}
impl Drop for GamepadManager { fn drop(&mut self) { self.stop(); } }

#[derive(Default, Clone, Copy, PartialEq, Eq)]
struct PadState { toggle_combo: bool, start: bool, back: bool, a: bool, b: bool, up: bool, down: bool, left: bool, right: bool }

fn process_pad(prev: &mut PadState, cur: PadState, osd: &mut bool, armed: &mut bool, last_dir: &mut Instant, tx: &Sender<TrayAction>) -> bool {
    if cur.toggle_combo && !prev.toggle_combo { *osd = !*osd; if !*osd { *armed = false; } }
    if *osd {
        if cur.start && !prev.start { *armed = !*armed; if tx.try_send(TrayAction::OsdOperate(u16::from(*armed))).is_err() { return false; } }
        if cur.a && !prev.a && tx.try_send(TrayAction::OsdOperate(6)).is_err() { return false; }
        if ((cur.b && !prev.b) || (cur.back && !prev.back)) && tx.try_send(TrayAction::OsdOperate(7)).is_err() { return false; }
        let dir = if cur.up { Some(2u16) } else if cur.down { Some(3) } else if cur.left { Some(5) } else if cur.right { Some(4) } else { None };
        let prev_dir = prev.up || prev.down || prev.left || prev.right;
        if let Some(op) = dir && (!prev_dir || last_dir.elapsed() >= Duration::from_millis(200)) {
            *last_dir = Instant::now();
            if tx.try_send(TrayAction::OsdOperate(op)).is_err() { return false; }
        }
    }
    *prev = cur;
    true
}

#[cfg(windows)]
mod platform {
    use std::mem::zeroed;
    use std::sync::Arc;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::thread;
    use std::time::{Duration, Instant};
    use async_channel::Sender;
    use windows_sys::Win32::UI::Input::XboxController::*;
    use super::{PadState, process_pad};
    use crate::system::tray::TrayAction;

    pub fn run_loop(running: Arc<AtomicBool>, tx: Sender<TrayAction>) {
        let (mut prev, mut osd, mut armed, mut last_dir) = (PadState::default(), false, false, Instant::now());
        while running.load(Ordering::Acquire) {
            let mut m = PadState::default();
            for idx in 0..4u32 {
                let mut st: XINPUT_STATE = unsafe { zeroed() };
                if unsafe { XInputGetState(idx, &mut st) } != 0 { continue; }
                let (gp, b) = (st.Gamepad, st.Gamepad.wButtons);
                m.toggle_combo |= (b & XINPUT_GAMEPAD_LEFT_SHOULDER != 0) && (b & XINPUT_GAMEPAD_RIGHT_SHOULDER != 0) && gp.bLeftTrigger > 200 && gp.bRightTrigger > 200;
                m.start |= b & XINPUT_GAMEPAD_START != 0; m.back |= b & XINPUT_GAMEPAD_BACK != 0;
                m.a |= b & XINPUT_GAMEPAD_A != 0; m.b |= b & XINPUT_GAMEPAD_B != 0;
                m.up |= b & XINPUT_GAMEPAD_DPAD_UP != 0 || gp.sThumbLY > 16000; m.down |= b & XINPUT_GAMEPAD_DPAD_DOWN != 0 || gp.sThumbLY < -16000;
                m.left |= b & XINPUT_GAMEPAD_DPAD_LEFT != 0 || gp.sThumbLX < -16000; m.right |= b & XINPUT_GAMEPAD_DPAD_RIGHT != 0 || gp.sThumbLX > 16000;
            }
            if !process_pad(&mut prev, m, &mut osd, &mut armed, &mut last_dir, &tx) { break; }
            thread::sleep(Duration::from_millis(20));
        }
    }
}

#[cfg(target_os = "linux")]
mod platform {
    use std::fs::OpenOptions;
    use std::io::{ErrorKind, Read};
    use std::os::fd::AsRawFd;
    use std::sync::Arc;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::thread;
    use std::time::{Duration, Instant};
    use async_channel::Sender;
    use super::{PadState, process_pad};
    use crate::system::tray::TrayAction;

    #[repr(C)]
    struct JsEvent { _time: u32, value: i16, kind: u8, number: u8 }

    pub fn run_loop(running: Arc<AtomicBool>, tx: Sender<TrayAction>) {
        let (mut prev, mut cur, mut osd, mut armed, mut last_dir) = (PadState::default(), PadState::default(), false, false, Instant::now());
        let (mut js_file, mut lb, mut rb, mut lt, mut rt) = (None, false, false, false, false);
        while running.load(Ordering::Acquire) {
            if js_file.is_none() {
                for i in 0..4 {
                    if let Ok(f) = OpenOptions::new().read(true).open(format!("/dev/input/js{i}")) {
                        unsafe { let fl = libc::fcntl(f.as_raw_fd(), libc::F_GETFL); libc::fcntl(f.as_raw_fd(), libc::F_SETFL, fl | libc::O_NONBLOCK); }
                        js_file = Some(f); break;
                    }
                }
            }
            if let Some(f) = &mut js_file {
                let mut raw = [0u8; 8];
                loop {
                    match f.read_exact(&mut raw) {
                        Ok(()) => {
                            let ev: JsEvent = unsafe { std::ptr::read_unaligned(raw.as_ptr().cast()) };
                            if ev.kind & 0x80 != 0 { continue; }
                            match ev.kind & 0x7F {
                                1 => { let p = ev.value != 0; match ev.number { 0 => cur.a = p, 1 => cur.b = p, 4 => lb = p, 5 => rb = p, 6 => cur.back = p, 7 => cur.start = p, _ => {} } }
                                2 => match ev.number { 0 | 6 => { cur.left = ev.value < -16000; cur.right = ev.value > 16000; } 1 | 7 => { cur.up = ev.value < -16000; cur.down = ev.value > 16000; } 2 => lt = ev.value > 16000, 5 => rt = ev.value > 16000, _ => {} },
                                _ => {}
                            }
                            cur.toggle_combo = lb && rb && lt && rt;
                        }
                        Err(e) if e.kind() == ErrorKind::WouldBlock => break,
                        Err(_) => { js_file = None; cur = PadState::default(); (lb, rb, lt, rt) = (false, false, false, false); break; }
                    }
                }
            }
            if !process_pad(&mut prev, cur, &mut osd, &mut armed, &mut last_dir, &tx) { break; }
            thread::sleep(Duration::from_millis(20));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn gamepad_osd_combo_navigation_and_nav_armed_reset() {
        let (tx, rx) = async_channel::unbounded();
        let (mut prev, mut osd, mut armed, mut last) = (PadState::default(), false, false, Instant::now() - Duration::from_secs(1));
        assert!(process_pad(&mut prev, PadState { a: true, ..Default::default() }, &mut osd, &mut armed, &mut last, &tx) && !osd && rx.try_recv().is_err());
        assert!(process_pad(&mut prev, PadState { toggle_combo: true, ..Default::default() }, &mut osd, &mut armed, &mut last, &tx) && osd);
        for (next, exp) in [(PadState { start: true, ..Default::default() }, 1u16), (PadState { up: true, ..Default::default() }, 2), (PadState { a: true, ..Default::default() }, 6), (PadState { b: true, ..Default::default() }, 7), (PadState { back: true, ..Default::default() }, 7)] {
            assert!(process_pad(&mut prev, next, &mut osd, &mut armed, &mut last, &tx));
            assert!(matches!(rx.try_recv().unwrap(), TrayAction::OsdOperate(op) if op == exp));
            assert!(process_pad(&mut prev, PadState::default(), &mut osd, &mut armed, &mut last, &tx));
        }
        assert!(armed);
        assert!(process_pad(&mut prev, PadState { toggle_combo: true, ..Default::default() }, &mut osd, &mut armed, &mut last, &tx) && !osd && !armed);
    }
}
