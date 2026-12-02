//! Gamepad EZ-OSD navigation (`Gamepad.cs` — XInput on Windows, `/dev/input/js*` on Linux).
//! Combo `LB + RB + LT + RT` toggles Gamepad OSD control; `START` opens/cycles OSD, D-pad/stick navigates,
//! `A` = Enter, `B`/`BACK` = Back (`VCP 0xEB`).

use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::Sender;
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use crate::tray::TrayAction;

pub struct GamepadManager {
    action_tx: Sender<TrayAction>,
    running: Arc<AtomicBool>,
    join: Option<JoinHandle<()>>,
}

impl GamepadManager {
    pub fn new(enabled: bool, action_tx: Sender<TrayAction>) -> Self {
        let mut mgr = Self {
            action_tx,
            running: Arc::new(AtomicBool::new(false)),
            join: None,
        };
        if enabled {
            mgr.start();
        }
        mgr
    }

    pub fn set_enabled(&mut self, enabled: bool) {
        if enabled && self.join.is_none() {
            self.start();
        } else if !enabled && self.join.is_some() {
            self.stop();
        }
    }

    fn start(&mut self) {
        self.running.store(true, Ordering::Release);
        let running = Arc::clone(&self.running);
        let tx = self.action_tx.clone();
        self.join = thread::Builder::new()
            .name("asusdisplay-gamepad".into())
            .spawn(move || platform::run_loop(running, tx))
            .ok();
    }

    pub fn stop(&mut self) {
        self.running.store(false, Ordering::Release);
        if let Some(join) = self.join.take() {
            let _ = join.join();
        }
    }
}

impl Drop for GamepadManager {
    fn drop(&mut self) {
        self.stop();
    }
}

#[derive(Default, Clone, Copy, PartialEq, Eq)]
struct PadState {
    toggle_combo: bool,
    start: bool,
    back: bool,
    a: bool,
    b: bool,
    up: bool,
    down: bool,
    left: bool,
    right: bool,
}

#[allow(dead_code)]
fn process_pad(
    prev: &mut PadState,
    cur: PadState,
    osd_active: &mut bool,
    nav_armed: &mut bool,
    last_dir_at: &mut Instant,
    tx: &Sender<TrayAction>,
) -> bool {
    if cur.toggle_combo && !prev.toggle_combo {
        *osd_active = !*osd_active;
    }
    if *osd_active {
        if cur.start && !prev.start {
            *nav_armed = !*nav_armed;
            let op = if *nav_armed { 1 } else { 0 };
            if tx.send(TrayAction::OsdOperate(op)).is_err() {
                return false;
            }
        }
        if cur.a && !prev.a && tx.send(TrayAction::OsdOperate(6)).is_err() {
            return false;
        }
        if ((cur.b && !prev.b) || (cur.back && !prev.back)) && tx.send(TrayAction::OsdOperate(7)).is_err() {
            return false;
        }
        let dir = if cur.up { Some(2u16) } else if cur.down { Some(3) } else if cur.left { Some(5) } else if cur.right { Some(4) } else { None };
        let prev_dir = prev.up || prev.down || prev.left || prev.right;
        if let Some(op) = dir
            && (!prev_dir || last_dir_at.elapsed() >= Duration::from_millis(200))
        {
            *last_dir_at = Instant::now();
            if tx.send(TrayAction::OsdOperate(op)).is_err() {
                return false;
            }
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
    use std::sync::mpsc::Sender;
    use std::thread;
    use std::time::{Duration, Instant};

    use windows_sys::Win32::UI::Input::XboxController::*;

    use super::{PadState, process_pad};
    use crate::tray::TrayAction;

    pub fn run_loop(running: Arc<AtomicBool>, tx: Sender<TrayAction>) {
        let mut prev = PadState::default();
        let mut osd_active = false;
        let mut nav_armed = false;
        let mut last_dir_at = Instant::now();

        while running.load(Ordering::Acquire) {
            let mut merged = PadState::default();
            for idx in 0..4u32 {
                let mut st: XINPUT_STATE = unsafe { zeroed() };
                if unsafe { XInputGetState(idx, &mut st) } != 0 {
                    continue;
                }
                let gp = st.Gamepad;
                let btns = gp.wButtons;
                let lb = btns & XINPUT_GAMEPAD_LEFT_SHOULDER != 0;
                let rb = btns & XINPUT_GAMEPAD_RIGHT_SHOULDER != 0;
                let lt = gp.bLeftTrigger > 200;
                let rt = gp.bRightTrigger > 200;
                merged.toggle_combo |= lb && rb && lt && rt;
                merged.start |= btns & XINPUT_GAMEPAD_START != 0;
                merged.back |= btns & XINPUT_GAMEPAD_BACK != 0;
                merged.a |= btns & XINPUT_GAMEPAD_A != 0;
                merged.b |= btns & XINPUT_GAMEPAD_B != 0;
                merged.up |= btns & XINPUT_GAMEPAD_DPAD_UP != 0 || gp.sThumbLY > 16000;
                merged.down |= btns & XINPUT_GAMEPAD_DPAD_DOWN != 0 || gp.sThumbLY < -16000;
                merged.left |= btns & XINPUT_GAMEPAD_DPAD_LEFT != 0 || gp.sThumbLX < -16000;
                merged.right |= btns & XINPUT_GAMEPAD_DPAD_RIGHT != 0 || gp.sThumbLX > 16000;
            }
            if !process_pad(&mut prev, merged, &mut osd_active, &mut nav_armed, &mut last_dir_at, &tx) {
                break;
            }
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
    use std::sync::mpsc::Sender;
    use std::thread;
    use std::time::{Duration, Instant};

    use super::{PadState, process_pad};
    use crate::tray::TrayAction;

    #[repr(C)]
    struct JsEvent {
        _time: u32,
        value: i16,
        kind: u8,
        number: u8,
    }

    pub fn run_loop(running: Arc<AtomicBool>, tx: Sender<TrayAction>) {
        let mut prev = PadState::default();
        let mut osd_active = false;
        let mut nav_armed = false;
        let mut last_dir_at = Instant::now();
        let mut js_file = None;
        let mut cur = PadState::default();
        let mut lb = false;
        let mut rb = false;
        let mut start_down = false;

        while running.load(Ordering::Acquire) {
            if js_file.is_none() {
                for i in 0..4 {
                    if let Ok(f) = OpenOptions::new().read(true).open(format!("/dev/input/js{i}")) {
                        unsafe {
                            let flags = libc::fcntl(f.as_raw_fd(), libc::F_GETFL);
                            libc::fcntl(f.as_raw_fd(), libc::F_SETFL, flags | libc::O_NONBLOCK);
                        }
                        js_file = Some(f);
                        break;
                    }
                }
            }

            if let Some(f) = &mut js_file {
                let mut raw = [0u8; 8];
                loop {
                    match f.read_exact(&mut raw) {
                        Ok(()) => {
                            let ev: JsEvent = unsafe { std::ptr::read_unaligned(raw.as_ptr().cast()) };
                            match ev.kind & 0x7F {
                                1 => {
                                    let p = ev.value != 0;
                                    match ev.number {
                                        0 => cur.a = p,
                                        1 => cur.b = p,
                                        4 => lb = p,
                                        5 => rb = p,
                                        6 => cur.back = p,
                                        7 => { start_down = p; cur.start = p; }
                                        _ => {}
                                    }
                                    cur.toggle_combo = lb && rb && start_down;
                                }
                                2 => match ev.number {
                                    0 | 6 => { cur.left = ev.value < -16000; cur.right = ev.value > 16000; }
                                    1 | 7 => { cur.up = ev.value < -16000; cur.down = ev.value > 16000; }
                                    _ => {}
                                },
                                _ => {}
                            }
                        }
                        Err(e) if e.kind() == ErrorKind::WouldBlock => break,
                        Err(_) => {
                            js_file = None;
                            cur = PadState::default();
                            break;
                        }
                    }
                }
            }

            if !process_pad(&mut prev, cur, &mut osd_active, &mut nav_armed, &mut last_dir_at, &tx) {
                break;
            }
            thread::sleep(Duration::from_millis(20));
        }
    }
}

#[cfg(not(any(windows, target_os = "linux")))]
mod platform {
    use super::*;
    pub fn run_loop(_: Arc<AtomicBool>, _: Sender<TrayAction>) {}
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::mpsc;

    #[test]
    fn gamepad_osd_combo_and_navigation() {
        let (tx, rx) = mpsc::channel();
        let mut prev = PadState::default();
        let mut osd_active = false;
        let mut nav_armed = false;
        let mut last_dir = Instant::now() - Duration::from_secs(1);

        // Press without enabling combo -> no OSD events.
        let mut cur = PadState { a: true, ..Default::default() };
        assert!(process_pad(&mut prev, cur, &mut osd_active, &mut nav_armed, &mut last_dir, &tx));
        assert!(!osd_active);
        assert!(rx.try_recv().is_err());

        // Toggle combo enables OSD mode on rising edge.
        cur = PadState { toggle_combo: true, ..Default::default() };
        assert!(process_pad(&mut prev, cur, &mut osd_active, &mut nav_armed, &mut last_dir, &tx));
        assert!(osd_active);

        // START arms (op=1), Up (op=2), A enters (op=6), B backs (op=7), Back backs (op=7).
        for (next, expected) in [
            (PadState { start: true, ..Default::default() }, 1u16),
            (PadState { up: true, ..Default::default() }, 2),
            (PadState { a: true, ..Default::default() }, 6),
            (PadState { b: true, ..Default::default() }, 7),
            (PadState { back: true, ..Default::default() }, 7),
            (PadState { start: true, ..Default::default() }, 0),
        ] {
            assert!(process_pad(&mut prev, next, &mut osd_active, &mut nav_armed, &mut last_dir, &tx));
            match rx.try_recv().unwrap() {
                TrayAction::OsdOperate(op) => assert_eq!(op, expected),
                other => panic!("unexpected tray action: {other:?}"),
            }
            // Release between presses so edges trigger cleanly.
            assert!(process_pad(&mut prev, PadState::default(), &mut osd_active, &mut nav_armed, &mut last_dir, &tx));
        }
    }
}
