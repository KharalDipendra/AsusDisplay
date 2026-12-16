//! Native OS overlays: Monitor Identify badges, OLED Target Mode dimmer veil, and MultiFrame drag-to-snap.

#[cfg(any(windows, test))]
fn rgb_to_colorref(rgb: u32) -> u32 { ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF) }

#[cfg(any(windows, test))]
fn clamp_bar_width(work_area_width: i32) -> i32 { 540.min((work_area_width - 40).max(1)) }

#[cfg(windows)]
mod platform {
    use std::mem::zeroed;
    use std::ptr::{null, null_mut};
    use std::sync::atomic::{AtomicBool, AtomicIsize, AtomicU32, Ordering};
    use std::sync::{Arc, Mutex, mpsc};
    use std::thread::{self, JoinHandle};
    use asusdisplay::multiframe::{MultiFrameConfig, layout_zones, snap_window_to_rect};
    use asusdisplay::os_controls::{DisplayOsInfo, ScreenRect, query_displays};
    use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, POINT, RECT, WPARAM};
    use windows_sys::Win32::Graphics::Gdi::*;
    use windows_sys::Win32::System::Threading::GetCurrentThreadId;
    use windows_sys::Win32::UI::WindowsAndMessaging::*;
    use super::{clamp_bar_width, rgb_to_colorref};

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

    struct DragCtx {
        config: MultiFrameConfig, dragging_hwnd: isize, initial_rect: RECT, drag_moved: bool, mouse_down: bool,
        displays: Vec<DisplayOsInfo>, active_zone: Option<(isize, ScreenRect)>, zone_count: usize, active_seg: Option<usize>,
        last_bar_rect: Option<ScreenRect>, last_mask_rect: Option<ScreenRect>, bar_hwnd: AtomicIsize, mask_hwnd: AtomicIsize,
    }
    static DRAG_CTX: Mutex<Option<DragCtx>> = Mutex::new(None);

    unsafe extern "system" fn mask_proc(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM) -> LRESULT {
        unsafe {
            if msg == WM_PAINT {
                let (mut ps, mut rc): (PAINTSTRUCT, RECT) = (zeroed(), zeroed());
                let hdc = BeginPaint(hwnd, &mut ps); GetClientRect(hwnd, &mut rc);
                let b = CreateSolidBrush(theme_colorrefs().2); FillRect(hdc, &rc, b); DeleteObject(b); EndPaint(hwnd, &ps);
                return 0;
            }
            DefWindowProcW(hwnd, msg, wp, lp)
        }
    }

    unsafe extern "system" fn bar_proc(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM) -> LRESULT {
        unsafe {
            if msg == WM_PAINT {
                let (mut ps, mut rc): (PAINTSTRUCT, RECT) = (zeroed(), zeroed());
                let hdc = BeginPaint(hwnd, &mut ps); GetClientRect(hwnd, &mut rc);
                let ((bg, txt, acc), packed) = (theme_colorrefs(), GetWindowLongPtrW(hwnd, GWLP_USERDATA) as usize);
                let (count, active_seg, bg_b, acc_b) = ((packed & 0xFF).max(1), (packed >> 8).checked_sub(1), CreateSolidBrush(bg), CreateSolidBrush(acc));
                FillRect(hdc, &rc, bg_b);
                let (seg_w, face) = ((rc.right - rc.left) / count as i32, wide("Segoe UI"));
                let hfont = CreateFontW(18, 0, 0, 0, 600, 0, 0, 0, 0, 0, 0, 0, 0, face.as_ptr());
                let old = SelectObject(hdc, hfont); SetBkMode(hdc, TRANSPARENT as i32);
                for i in 0..count {
                    let mut s_rc = RECT { left: rc.left + i as i32 * seg_w, top: rc.top, bottom: rc.bottom, right: if i + 1 == count { rc.right } else { rc.left + (i as i32 + 1) * seg_w } };
                    if active_seg == Some(i) { FillRect(hdc, &s_rc, acc_b); SetTextColor(hdc, bg); } else { FrameRect(hdc, &s_rc, acc_b); SetTextColor(hdc, txt); }
                    let label: Vec<u16> = format!("Zone {}", i + 1).encode_utf16().collect();
                    DrawTextW(hdc, label.as_ptr(), label.len() as i32, &mut s_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }
                SelectObject(hdc, old); DeleteObject(hfont); DeleteObject(bg_b); DeleteObject(acc_b); EndPaint(hwnd, &ps);
                return 0;
            }
            DefWindowProcW(hwnd, msg, wp, lp)
        }
    }

    unsafe extern "system" fn mouse_hook_proc(code: i32, wp: WPARAM, lp: LPARAM) -> LRESULT {
        unsafe {
            if code >= 0 && let Ok(mut g) = DRAG_CTX.try_lock() && let Some(ctx) = g.as_mut() {
                let (info, bar, mask) = (&*(lp as *const MSLLHOOKSTRUCT), ctx.bar_hwnd.load(Ordering::Relaxed) as HWND, ctx.mask_hwnd.load(Ordering::Relaxed) as HWND);
                match wp as u32 {
                    WM_LBUTTONDOWN => {
                        let (fg, mut r): (_, RECT) = (GetForegroundWindow(), zeroed());
                        if !fg.is_null() && fg != bar && fg != mask && GetWindowRect(fg, &mut r) != 0 {
                            (ctx.mouse_down, ctx.drag_moved, ctx.dragging_hwnd, ctx.initial_rect, ctx.active_zone, ctx.active_seg) = (true, false, fg as isize, r, None, None);
                        }
                    }
                    WM_MOUSEMOVE if ctx.mouse_down && ctx.dragging_hwnd != 0 => {
                        let mut r: RECT = zeroed();
                        if !ctx.drag_moved && GetWindowRect(ctx.dragging_hwnd as HWND, &mut r) != 0 && ((r.left - ctx.initial_rect.left).abs() > 8 || (r.top - ctx.initial_rect.top).abs() > 8) { ctx.drag_moved = true; }
                        let pt: POINT = info.pt;
                        if ctx.drag_moved && let Some(d) = ctx.displays.iter().find(|d| pt.x >= d.bounds.x && pt.x < d.bounds.x + d.bounds.width && pt.y >= d.bounds.y && pt.y < d.bounds.y + d.bounds.height) {
                            let wa = d.work_area;
                            let bw = clamp_bar_width(wa.width);
                            let (bx, by) = (wa.x + (wa.width - bw) / 2, wa.y + 8);
                            let (bar_rect, zones) = (ScreenRect { x: bx, y: by, width: bw, height: 44 }, layout_zones(ctx.config.favorites[0], wa));
                            let n = zones.len().max(1);
                            let seg = (pt.y >= by && pt.y <= by + 72 && pt.x >= bx && pt.x <= bx + bw).then(|| ((pt.x - bx) * n as i32 / bw.max(1)).clamp(0, n as i32 - 1) as usize);
                            if !bar.is_null() && ctx.last_bar_rect != Some(bar_rect) { let _ = SetWindowPos(bar, HWND_TOPMOST, bx, by, bw, 44, SWP_NOACTIVATE | SWP_SHOWWINDOW); ctx.last_bar_rect = Some(bar_rect); }
                            if !bar.is_null() && (ctx.zone_count != n || ctx.active_seg != seg) {
                                (ctx.zone_count, ctx.active_seg) = (n, seg);
                                SetWindowLongPtrW(bar, GWLP_USERDATA, ((n & 0xFF) | (seg.map_or(0, |s| s + 1) << 8)) as isize); InvalidateRect(bar, null(), 0);
                            }
                            if let Some(s) = seg {
                                let t = zones[s]; ctx.active_zone = Some((ctx.dragging_hwnd, t));
                                if !mask.is_null() && ctx.last_mask_rect != Some(t) { let _ = SetWindowPos(mask, HWND_TOPMOST, t.x, t.y, t.width, t.height, SWP_NOACTIVATE | SWP_SHOWWINDOW); InvalidateRect(mask, null(), 0); ctx.last_mask_rect = Some(t); }
                            } else { ctx.active_zone = None; if !mask.is_null() && ctx.last_mask_rect.take().is_some() { let _ = ShowWindow(mask, SW_HIDE); } }
                        }
                    }
                    WM_LBUTTONUP => {
                        let snap = ctx.active_zone.take();
                        (ctx.mouse_down, ctx.drag_moved, ctx.dragging_hwnd, ctx.active_seg) = (false, false, 0, None);
                        if !bar.is_null() && ctx.last_bar_rect.take().is_some() { let _ = ShowWindow(bar, SW_HIDE); }
                        if !mask.is_null() && ctx.last_mask_rect.take().is_some() { let _ = ShowWindow(mask, SW_HIDE); }
                        if let Some((hwnd_raw, target)) = snap { let _ = snap_window_to_rect(hwnd_raw as usize, target); }
                    }
                    _ => {}
                }
            }
            CallNextHookEx(null_mut(), code, wp, lp)
        }
    }

    pub struct MultiFrameHookManager { thread: OverlayThread, enabled: bool, cached_displays: Arc<Mutex<Vec<DisplayOsInfo>>> }
    impl MultiFrameHookManager {
        pub fn new(config: MultiFrameConfig) -> Self {
            let (on, mut m) = (config.enabled, Self { thread: OverlayThread::new(), enabled: false, cached_displays: Arc::new(Mutex::new(Vec::new())) });
            if on { m.reload(config); } m
        }
        pub fn update_displays(&self, displays: Vec<DisplayOsInfo>) {
            if let Ok(mut d) = self.cached_displays.lock() { *d = displays.clone(); }
            if let Ok(mut g) = DRAG_CTX.lock() && let Some(ctx) = g.as_mut() { ctx.displays = displays; }
        }
        pub fn reload(&mut self, config: MultiFrameConfig) {
            if let Ok(mut g) = DRAG_CTX.lock() && let Some(ctx) = g.as_mut() { ctx.config = config.clone(); }
            if config.enabled == self.enabled && (config.enabled == self.thread.is_running()) { return; }
            self.stop(); self.enabled = config.enabled;
            if !config.enabled { return; }
            let initial_displays = { let c = self.cached_displays.lock().map(|d| d.clone()).unwrap_or_default(); if c.is_empty() { query_displays() } else { c } };
            self.thread.spawn("asusdisplay-multiframe", move |running| unsafe {
                let bar = register_and_create("AsusDisplayMFBar", Some(bar_proc), null_mut(), WS_EX_TOPMOST | EX_OVERLAY, WS_POPUP, (0, 0, 500, 44), 228);
                let mask = register_and_create("AsusDisplayMFMask", Some(mask_proc), null_mut(), WS_EX_TOPMOST | EX_OVERLAY, WS_POPUP, (0, 0, 100, 100), 96);
                if let Ok(mut g) = DRAG_CTX.lock() {
                    *g = Some(DragCtx {
                        config, dragging_hwnd: 0, initial_rect: zeroed(), drag_moved: false, mouse_down: false, displays: initial_displays,
                        active_zone: None, zone_count: 0, active_seg: None, last_bar_rect: None, last_mask_rect: None,
                        bar_hwnd: AtomicIsize::new(bar as isize), mask_hwnd: AtomicIsize::new(mask as isize),
                    });
                }
                let (hook, mut msg): (_, MSG) = (SetWindowsHookExW(WH_MOUSE_LL, Some(mouse_hook_proc), null_mut(), 0), zeroed());
                while running.load(Ordering::SeqCst) && GetMessageW(&mut msg, null_mut(), 0, 0) > 0 { TranslateMessage(&msg); DispatchMessageW(&msg); }
                if !hook.is_null() { UnhookWindowsHookEx(hook); }
                if let Ok(mut g) = DRAG_CTX.lock() { *g = None; }
                for h in [bar, mask] { if !h.is_null() { DestroyWindow(h); } }
            });
        }
        pub fn stop(&mut self) { self.thread.stop(); self.enabled = false; }
    }
}

#[cfg(not(windows))]
mod platform {
    use asusdisplay::multiframe::MultiFrameConfig;
    use asusdisplay::os_controls::{DisplayOsInfo, ScreenRect};
    pub fn flash_monitor_numbers(_: Vec<DisplayOsInfo>) {}
    pub struct TargetModeManager;
    impl TargetModeManager { pub fn new() -> Self { Self } pub fn sync(&mut self, _: bool, _: Option<ScreenRect>) {} pub fn stop(&mut self) {} }
    pub struct MultiFrameHookManager;
    impl MultiFrameHookManager { pub fn new(_: MultiFrameConfig) -> Self { Self } pub fn update_displays(&self, _: Vec<DisplayOsInfo>) {} pub fn reload(&mut self, _: MultiFrameConfig) {} pub fn stop(&mut self) {} }
}

pub use platform::{MultiFrameHookManager, TargetModeManager, flash_monitor_numbers};

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn colorref_conversion_and_bar_width_clamp() {
        assert_eq!((rgb_to_colorref(0x1f1d2e), rgb_to_colorref(0xc4a7e7)), (0x002e_1d1f, 0x00e7_a7c4));
        assert_eq!((clamp_bar_width(1920), clamp_bar_width(400), clamp_bar_width(20)), (540, 360, 1));
    }
}
