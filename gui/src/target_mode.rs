//! OLED Target Mode (`TargetModeWindow.xaml.cs`):
//! Places a click-through semi-transparent black dimmer veil over inactive areas while keeping the active foreground window bright.

#[cfg(windows)]
mod platform {
    use std::mem::zeroed;
    use std::ptr::{null, null_mut};
    use std::sync::Arc;
    use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
    use std::thread::{self, JoinHandle};

    use asusdisplay::os_controls::ScreenRect;
    use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, WPARAM};
    use windows_sys::Win32::Graphics::Gdi::{CreateSolidBrush, HBRUSH};
    use windows_sys::Win32::System::Threading::GetCurrentThreadId;
    use windows_sys::Win32::UI::WindowsAndMessaging::*;

    const ID_POLL_TIMER: usize = 1;

    unsafe extern "system" fn wnd_proc(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM) -> LRESULT {
        unsafe { DefWindowProcW(hwnd, msg, wp, lp) }
    }

    pub struct TargetModeManager {
        running: Arc<AtomicBool>,
        tid: Arc<AtomicU32>,
        join: Option<JoinHandle<()>>,
        current_rect: Option<ScreenRect>,
    }

    impl TargetModeManager {
        pub fn new() -> Self {
            Self {
                running: Arc::new(AtomicBool::new(false)),
                tid: Arc::new(AtomicU32::new(0)),
                join: None,
                current_rect: None,
            }
        }

        pub fn sync(&mut self, enabled: bool, rect: Option<ScreenRect>) {
            let want = enabled.then_some(rect).flatten();
            if want == self.current_rect && (want.is_some() == self.join.is_some()) {
                return;
            }
            self.stop();
            self.current_rect = want;
            let Some(bounds) = want else { return };

            self.running.store(true, Ordering::Release);
            let running = Arc::clone(&self.running);
            let tid_slot = Arc::clone(&self.tid);
            tid_slot.store(0, Ordering::Release);

            self.join = thread::Builder::new()
                .name("asusdisplay-target-mode".into())
                .spawn(move || unsafe {
                    let tid = GetCurrentThreadId();
                    let cls_name: Vec<u16> = "AsusDisplayTargetVeil".encode_utf16().chain([0]).collect();
                    let black_brush: HBRUSH = CreateSolidBrush(0x0000_0000);
                    let mut wc: WNDCLASSW = zeroed();
                    wc.lpfnWndProc = Some(wnd_proc);
                    wc.hbrBackground = black_brush;
                    wc.lpszClassName = cls_name.as_ptr();
                    let _ = RegisterClassW(&wc);

                    let ex = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
                    let hwnd = CreateWindowExW(
                        ex,
                        cls_name.as_ptr(),
                        null(),
                        WS_POPUP | WS_VISIBLE,
                        bounds.x,
                        bounds.y,
                        bounds.width,
                        bounds.height,
                        null_mut(),
                        null_mut(),
                        null_mut(),
                        null(),
                    );
                    if hwnd.is_null() {
                        return;
                    }
                    // #70000000 (~44% black veil).
                    SetLayeredWindowAttributes(hwnd, 0, 112, LWA_ALPHA);
                    let _ = SetTimer(hwnd, ID_POLL_TIMER, 250, None);
                    tid_slot.store(tid, Ordering::Release);

                    let mut last_fg: HWND = null_mut();
                    let mut msg: MSG = zeroed();
                    while running.load(Ordering::Acquire) && GetMessageW(&mut msg, null_mut(), 0, 0) > 0 {
                        if msg.message == WM_TIMER {
                            let fg = GetForegroundWindow();
                            if !fg.is_null() && fg != hwnd && fg != last_fg {
                                last_fg = fg;
                                // Keep the veil immediately behind the active foreground window.
                                let _ = SetWindowPos(hwnd, fg, bounds.x, bounds.y, bounds.width, bounds.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                            }
                        } else {
                            TranslateMessage(&msg);
                            DispatchMessageW(&msg);
                        }
                    }
                    let _ = KillTimer(hwnd, ID_POLL_TIMER);
                    let _ = DestroyWindow(hwnd);
                    tid_slot.store(0, Ordering::Release);
                })
                .ok();
        }

        pub fn stop(&mut self) {
            self.running.store(false, Ordering::Release);
            let tid = self.tid.load(Ordering::Acquire);
            if tid != 0 {
                unsafe { PostThreadMessageW(tid, WM_QUIT, 0, 0) };
            }
            if let Some(join) = self.join.take() {
                let _ = join.join();
            }
            self.current_rect = None;
        }
    }

    impl Drop for TargetModeManager {
        fn drop(&mut self) {
            self.stop();
        }
    }
}

#[cfg(not(windows))]
mod platform {
    use asusdisplay::os_controls::ScreenRect;

    pub struct TargetModeManager;
    impl TargetModeManager {
        pub fn new() -> Self { Self }
        pub fn sync(&mut self, _enabled: bool, _rect: Option<ScreenRect>) {}
        pub fn stop(&mut self) {}
    }
}

pub use platform::TargetModeManager;
