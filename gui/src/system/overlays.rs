//! Native OS overlays: Monitor Identify badges and OLED Target Mode dimmer veil.

#[cfg(any(windows, test))]
fn rgb_to_colorref(rgb: u32) -> u32 { ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF) }

#[cfg(windows)]
mod platform {
    use std::mem::zeroed;
    use std::ptr::{null, null_mut};
    use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
    use std::sync::{Arc, mpsc};
    use std::thread::{self, JoinHandle};
    use asusdisplay::os_controls::{DisplayOsInfo, ScreenRect};
    use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, RECT, WPARAM};
    use windows_sys::Win32::Graphics::Gdi::*;
    use windows_sys::Win32::System::Threading::GetCurrentThreadId;
    use windows_sys::Win32::UI::WindowsAndMessaging::*;
    use super::rgb_to_colorref;

    const ID_POLL_TIMER: usize = 1;
    const EX_OVERLAY: u32 = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;

    fn wide(s: &str) -> Vec<u16> { s.encode_utf16().chain([0]).collect() }
    fn theme_colorrefs() -> (u32, u32, u32) { let (s, t, a) = crate::theme::palette_rgb_u32(); (rgb_to_colorref(s), rgb_to_colorref(t), rgb_to_colorref(a)) }

    unsafe fn register_and_create(name: &str, proc: WNDPROC, bg: HBRUSH, ex: u32, style: u32, (x, y, w, h): (i32, i32, i32, i32), alpha: u8) -> HWND {
        let (cls, mut wc): (_, WNDCLASSW) = (wide(name), unsafe { zeroed() });
        (wc.lpfnWndProc, wc.hbrBackground, wc.lpszClassName) = (proc, bg, cls.as_ptr());
        unsafe { RegisterClassW(&wc) };
        let hwnd = unsafe { CreateWindowExW(ex, cls.as_ptr(), null(), style, x, y, w, h, null_mut(), null_mut(), null_mut(), null()) };
        if !hwnd.is_null() { unsafe { SetLayeredWindowAttributes(hwnd, 0, alpha, LWA_ALPHA) }; }
        hwnd
    }

    struct OverlayThread { running: Arc<AtomicBool>, tid: Arc<AtomicU32>, join: Option<JoinHandle<()>> }
    impl OverlayThread {
        fn new() -> Self { Self { running: Arc::new(AtomicBool::new(false)), tid: Arc::new(AtomicU32::new(0)), join: None } }
        fn is_running(&self) -> bool { self.join.is_some() }
        fn spawn(&mut self, name: &str, f: impl FnOnce(Arc<AtomicBool>) + Send + 'static) {
            self.stop(); self.running.store(true, Ordering::SeqCst); self.tid.store(0, Ordering::SeqCst);
            let (running, tid_slot, (rtx, rrx)) = (Arc::clone(&self.running), Arc::clone(&self.tid), mpsc::sync_channel::<u32>(1));
            self.join = thread::Builder::new().name(name.into()).spawn(move || {
                unsafe { let mut m: MSG = zeroed(); PeekMessageW(&mut m, null_mut(), 0, 0, PM_NOREMOVE); let tid = GetCurrentThreadId(); tid_slot.store(tid, Ordering::SeqCst); let _ = rtx.send(tid); }
                f(running); tid_slot.store(0, Ordering::SeqCst);
            }).ok();
            if self.join.is_some() { let _ = rrx.recv(); }
        }
        fn stop(&mut self) {
            self.running.store(false, Ordering::SeqCst);
            let tid = self.tid.load(Ordering::SeqCst);
            if tid != 0 { unsafe { PostThreadMessageW(tid, WM_QUIT, 0, 0) }; }
            if let Some(j) = self.join.take() { let _ = j.join(); }
        }
    }
    impl Drop for OverlayThread { fn drop(&mut self) { self.stop(); } }

    pub fn flash_monitor_numbers(displays: Vec<DisplayOsInfo>) {
        if displays.is_empty() { return; }
        let _ = thread::Builder::new().name("asusdisplay-identify".into()).spawn(move || unsafe {
            unsafe extern "system" fn badge_proc(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM) -> LRESULT {
                unsafe {
                    if msg == WM_PAINT {
                        let (mut ps, mut rc): (PAINTSTRUCT, RECT) = (zeroed(), zeroed());
                        let hdc = BeginPaint(hwnd, &mut ps); GetClientRect(hwnd, &mut rc);
                        let (bg, txt, acc) = theme_colorrefs();
                        let (bg_b, brd_b) = (CreateSolidBrush(bg), CreateSolidBrush(acc));
                        FillRect(hdc, &rc, bg_b); FrameRect(hdc, &rc, brd_b); DeleteObject(bg_b); DeleteObject(brd_b);
                        SetBkMode(hdc, TRANSPARENT as i32); SetTextColor(hdc, txt);
                        let (lbl, face): (Vec<u16>, _) = ((GetWindowLongPtrW(hwnd, GWLP_USERDATA) + 1).to_string().encode_utf16().collect(), wide("Segoe UI"));
                        let hfont = CreateFontW(72, 0, 0, 0, 700, 0, 0, 0, 0, 0, 0, 0, 0, face.as_ptr());
                        let old = SelectObject(hdc, hfont);
                        DrawTextW(hdc, lbl.as_ptr(), lbl.len() as i32, &mut rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                        SelectObject(hdc, old); DeleteObject(hfont); EndPaint(hwnd, &ps);
                        return 0;
                    }
                    DefWindowProcW(hwnd, msg, wp, lp)
                }
            }
            let hwnds: Vec<HWND> = displays.iter().enumerate().filter_map(|(i, d)| {
                let h = register_and_create("AsusDisplayBadge", Some(badge_proc), null_mut(), WS_EX_TOPMOST | EX_OVERLAY, WS_POPUP | WS_VISIBLE, (d.work_area.x + 28, d.work_area.y + d.work_area.height - 138, 180, 110), 224);
                (!h.is_null()).then(|| { SetWindowLongPtrW(h, GWLP_USERDATA, i as isize); InvalidateRect(h, null(), 1); h })
            }).collect();
            let (start, mut msg): (_, MSG) = (std::time::Instant::now(), zeroed());
            while start.elapsed() < std::time::Duration::from_secs(2) {
                while PeekMessageW(&mut msg, null_mut(), 0, 0, PM_REMOVE) != 0 { TranslateMessage(&msg); DispatchMessageW(&msg); }
                thread::sleep(std::time::Duration::from_millis(30));
            }
            for h in hwnds { DestroyWindow(h); }
        });
    }

    unsafe extern "system" fn plain_proc(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM) -> LRESULT { unsafe { DefWindowProcW(hwnd, msg, wp, lp) } }

    pub struct TargetModeManager { thread: OverlayThread, current_rect: Option<ScreenRect> }
    impl TargetModeManager {
        pub fn new() -> Self { Self { thread: OverlayThread::new(), current_rect: None } }
        pub fn sync(&mut self, enabled: bool, rect: Option<ScreenRect>) {
            let want = enabled.then_some(rect).flatten();
            if want == self.current_rect && (want.is_some() == self.thread.is_running()) { return; }
            self.stop(); self.current_rect = want;
            let Some(b) = want else { return };
            self.thread.spawn("asusdisplay-target-mode", move |running| unsafe {
                let hwnd = register_and_create("AsusDisplayTargetVeil", Some(plain_proc), GetStockObject(BLACK_BRUSH), EX_OVERLAY, WS_POPUP | WS_VISIBLE, (b.x, b.y, b.width, b.height), 112);
                if hwnd.is_null() { return; }
                let _ = SetTimer(hwnd, ID_POLL_TIMER, 250, None);
                let (mut last_fg, mut msg): (HWND, MSG) = (null_mut(), zeroed());
                while running.load(Ordering::SeqCst) && GetMessageW(&mut msg, null_mut(), 0, 0) > 0 {
                    if msg.message == WM_TIMER {
                        let fg = GetForegroundWindow();
                        if !fg.is_null() && fg != hwnd && fg != last_fg { last_fg = fg; let _ = SetWindowPos(hwnd, fg, b.x, b.y, b.width, b.height, SWP_NOACTIVATE | SWP_SHOWWINDOW); }
                    } else { TranslateMessage(&msg); DispatchMessageW(&msg); }
                }
                let _ = KillTimer(hwnd, ID_POLL_TIMER); let _ = DestroyWindow(hwnd);
            });
        }
        pub fn stop(&mut self) { self.thread.stop(); self.current_rect = None; }
    }
}

#[cfg(not(windows))]
mod platform {
    use asusdisplay::os_controls::{DisplayOsInfo, ScreenRect};
    pub fn flash_monitor_numbers(_: Vec<DisplayOsInfo>) {}
    pub struct TargetModeManager;
    impl TargetModeManager { pub fn new() -> Self { Self } pub fn sync(&mut self, _: bool, _: Option<ScreenRect>) {} pub fn stop(&mut self) {} }
}

pub use platform::{TargetModeManager, flash_monitor_numbers};

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn colorref_conversion() {
        assert_eq!((rgb_to_colorref(0x1f1d2e), rgb_to_colorref(0xc4a7e7)), (0x002e_1d1f, 0x00e7_a7c4));
    }
}
