use std::sync::mpsc::Sender;

use crate::tray::TrayAction;

#[cfg(windows)]
mod platform {
    use std::mem::zeroed;
    use std::ptr::null_mut;
    use std::sync::Arc;
    use std::sync::atomic::{AtomicU32, Ordering};
    use std::sync::mpsc::Sender;
    use std::thread::{self, JoinHandle};

    use windows_sys::Win32::System::Threading::GetCurrentThreadId;
    use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
        MOD_ALT, MOD_CONTROL, MOD_NOREPEAT, RegisterHotKey, UnregisterHotKey, VK_DOWN, VK_UP,
    };
    use windows_sys::Win32::UI::WindowsAndMessaging::{
        GetMessageW, MSG, PostThreadMessageW, WM_HOTKEY, WM_QUIT,
    };

    use crate::tray::TrayAction;

    const ID_BRIGHT_UP: i32 = 1;
    const ID_BRIGHT_DOWN: i32 = 2;
    const ID_CROSSHAIR: i32 = 3;
    const ID_FPS: i32 = 4;
    const ID_INPUT: i32 = 5;

    pub struct HotkeyManager {
        action_tx: Sender<TrayAction>,
        thread_id: Arc<AtomicU32>,
        join: Option<JoinHandle<()>>,
    }

    impl HotkeyManager {
        pub fn new(enabled: bool, action_tx: Sender<TrayAction>) -> Self {
            let mut mgr = Self {
                action_tx,
                thread_id: Arc::new(AtomicU32::new(0)),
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
            let tx = self.action_tx.clone();
            let tid_slot = Arc::clone(&self.thread_id);
            tid_slot.store(0, Ordering::Release);

            let handle = thread::Builder::new()
                .name("asusdisplay-hotkeys".into())
                .spawn(move || {
                    // SAFETY: Win32 thread-local message queue and hotkey registration.
                    unsafe {
                        let tid = GetCurrentThreadId();
                        let mods = MOD_CONTROL | MOD_ALT | MOD_NOREPEAT;
                        let bindings: [(i32, u32); 5] = [
                            (ID_BRIGHT_UP, u32::from(VK_UP)),
                            (ID_BRIGHT_DOWN, u32::from(VK_DOWN)),
                            (ID_CROSSHAIR, u32::from(b'C')),
                            (ID_FPS, u32::from(b'F')),
                            (ID_INPUT, u32::from(b'K')),
                        ];
                        for &(id, vk) in &bindings {
                            let _ = RegisterHotKey(null_mut(), id, mods, vk);
                        }
                        // Force message queue creation before publishing tid.
                        let mut msg: MSG = zeroed();
                        tid_slot.store(tid, Ordering::Release);

                        while GetMessageW(&mut msg, null_mut(), 0, 0) > 0 {
                            if msg.message == WM_HOTKEY {
                                let action = match msg.wParam as i32 {
                                    ID_BRIGHT_UP => Some(TrayAction::StepBrightness(10)),
                                    ID_BRIGHT_DOWN => Some(TrayAction::StepBrightness(-10)),
                                    ID_CROSSHAIR => Some(TrayAction::ToggleCrosshair),
                                    ID_FPS => Some(TrayAction::CycleFpsCounter),
                                    ID_INPUT => Some(TrayAction::CycleInput),
                                    _ => None,
                                };
                                if let Some(act) = action
                                    && tx.send(act).is_err()
                                {
                                    break;
                                }
                            }
                        }

                        for &(id, _) in &bindings {
                            let _ = UnregisterHotKey(null_mut(), id);
                        }
                    }
                    tid_slot.store(0, Ordering::Release);
                })
                .ok();
            self.join = handle;
        }

        pub fn stop(&mut self) {
            let tid = self.thread_id.load(Ordering::Acquire);
            if tid != 0 {
                // SAFETY: `tid` is our hotkey message-loop thread.
                unsafe { PostThreadMessageW(tid, WM_QUIT, 0, 0) };
            }
            if let Some(join) = self.join.take() {
                let _ = join.join();
            }
        }
    }

    impl Drop for HotkeyManager {
        fn drop(&mut self) {
            self.stop();
        }
    }
}

#[cfg(not(windows))]
mod platform {
    use std::sync::mpsc::Sender;

    use crate::tray::TrayAction;

    pub struct HotkeyManager;

    impl HotkeyManager {
        pub fn new(_enabled: bool, _action_tx: Sender<TrayAction>) -> Self {
            Self
        }

        #[allow(dead_code)]
        pub fn set_enabled(&mut self, _enabled: bool) {}

        pub fn stop(&mut self) {}
    }
}

pub use platform::HotkeyManager;

#[allow(dead_code)]
pub fn spawn(enabled: bool, action_tx: Sender<TrayAction>) -> HotkeyManager {
    HotkeyManager::new(enabled, action_tx)
}
