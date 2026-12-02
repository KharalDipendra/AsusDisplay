//! MultiFrame / Monitor-Identify native overlays (`ShowNumberWindow`, `MaskWindow`, `MultiFrameWindow`).

use asusdisplay::os_controls::DisplayOsInfo;

#[cfg(windows)]
mod platform {
    use std::mem::zeroed;
    use std::ptr::{null, null_mut};
    use std::sync::atomic::{AtomicBool, AtomicIsize, AtomicU32, Ordering};
    use std::sync::{Arc, Mutex};
    use std::thread::{self, JoinHandle};

    use asusdisplay::multiframe::{MultiFrameConfig, layout_zones, snap_window_to_rect};
    use asusdisplay::os_controls::{DisplayOsInfo, ScreenRect, query_displays};
    use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, POINT, RECT, WPARAM};
    use windows_sys::Win32::Graphics::Gdi::*;
    use windows_sys::Win32::System::Threading::GetCurrentThreadId;
    use windows_sys::Win32::UI::WindowsAndMessaging::*;

    /// Flashes translucent monitor index badges ("1", "2", ...) for 2 seconds (`ShowNumberWindow`).
    pub fn flash_monitor_numbers(displays: Vec<DisplayOsInfo>) {
        if displays.is_empty() {
            return;
        }
        let _ = thread::Builder::new().name("asusdisplay-identify".into()).spawn(move || unsafe {
            unsafe extern "system" fn badge_proc(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM) -> LRESULT {
                unsafe {
                    if msg == WM_PAINT {
                        let mut ps: PAINTSTRUCT = zeroed();
                        let hdc = BeginPaint(hwnd, &mut ps);
                        let mut rc: RECT = zeroed();
                        GetClientRect(hwnd, &mut rc);
                        SetBkMode(hdc, TRANSPARENT as i32);
                        SetTextColor(hdc, 0x00F4_DEE0); // Rosé Pine text RGB
                        let label = (GetWindowLongPtrW(hwnd, GWLP_USERDATA) + 1).to_string();
                        let wide: Vec<u16> = label.encode_utf16().collect();
                        let hfont = CreateFontW(
                            72, 0, 0, 0, 700, 0, 0, 0, 0, 0, 0, 0, 0,
                            "Segoe UI\0".encode_utf16().collect::<Vec<u16>>().as_ptr(),
                        );
                        let old = SelectObject(hdc, hfont);
                        DrawTextW(hdc, wide.as_ptr(), wide.len() as i32, &mut rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                        SelectObject(hdc, old);
                        DeleteObject(hfont);
                        EndPaint(hwnd, &ps);
                        return 0;
                    }
                    DefWindowProcW(hwnd, msg, wp, lp)
                }
            }

            let cls: Vec<u16> = "AsusDisplayBadge".encode_utf16().chain([0]).collect();
            let brush = CreateSolidBrush(0x0024_1719);
            let mut wc: WNDCLASSW = zeroed();
            wc.lpfnWndProc = Some(badge_proc);
            wc.hbrBackground = brush;
            wc.lpszClassName = cls.as_ptr();
            RegisterClassW(&wc);

            let mut hwnds = Vec::new();
            for (idx, d) in displays.iter().enumerate() {
                let w = 180;
                let h = 110;
                let x = d.work_area.x + 28;
                let y = d.work_area.y + d.work_area.height - h - 28;
                let hwnd = CreateWindowExW(
                    WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                    cls.as_ptr(),
                    null(),
                    WS_POPUP | WS_VISIBLE,
                    x,
                    y,
                    w,
                    h,
                    null_mut(),
                    null_mut(),
                    null_mut(),
                    null(),
                );
                if !hwnd.is_null() {
                    SetWindowLongPtrW(hwnd, GWLP_USERDATA, idx as isize);
                    SetLayeredWindowAttributes(hwnd, 0, 220, LWA_ALPHA);
                    InvalidateRect(hwnd, null(), 1);
                    hwnds.push(hwnd);
                }
            }
            let start = std::time::Instant::now();
            let mut msg: MSG = zeroed();
            while start.elapsed() < std::time::Duration::from_secs(2) {
                while PeekMessageW(&mut msg, null_mut(), 0, 0, PM_REMOVE) != 0 {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                thread::sleep(std::time::Duration::from_millis(30));
            }
            for hwnd in hwnds {
                DestroyWindow(hwnd);
            }
        });
    }

    struct DragCtx {
        config: MultiFrameConfig,
        dragging_hwnd: isize,
        initial_rect: RECT,
        drag_moved: bool,
        mouse_down: bool,
        displays: Vec<DisplayOsInfo>,
        active_zone: Option<(isize, ScreenRect)>,
        bar_hwnd: AtomicIsize,
        mask_hwnd: AtomicIsize,
    }

    static DRAG_CTX: Mutex<Option<DragCtx>> = Mutex::new(None);

    unsafe extern "system" fn mask_proc(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM) -> LRESULT {
        unsafe { DefWindowProcW(hwnd, msg, wp, lp) }
    }

    unsafe extern "system" fn bar_proc(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM) -> LRESULT {
        unsafe {
            if msg == WM_PAINT {
                let mut ps: PAINTSTRUCT = zeroed();
                let hdc = BeginPaint(hwnd, &mut ps);
                SetBkMode(hdc, TRANSPARENT as i32);
                SetTextColor(hdc, 0x00F4_DEE0);
                let msg_txt: Vec<u16> = "MultiFrame Zones — Drop onto zone 1..4 on top bar or release".encode_utf16().collect();
                let mut rc: RECT = zeroed();
                GetClientRect(hwnd, &mut rc);
                DrawTextW(hdc, msg_txt.as_ptr(), msg_txt.len() as i32, &mut rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                EndPaint(hwnd, &ps);
                return 0;
            }
            DefWindowProcW(hwnd, msg, wp, lp)
        }
    }

    unsafe extern "system" fn mouse_hook_proc(code: i32, wp: WPARAM, lp: LPARAM) -> LRESULT {
        unsafe {
            if code >= 0 && let Ok(mut guard) = DRAG_CTX.try_lock() && let Some(ctx) = guard.as_mut() {
                let info = &*(lp as *const MSLLHOOKSTRUCT);
                match wp as u32 {
                    WM_LBUTTONDOWN => {
                        let fg = GetForegroundWindow();
                        let bar = ctx.bar_hwnd.load(Ordering::Relaxed) as HWND;
                        let mask = ctx.mask_hwnd.load(Ordering::Relaxed) as HWND;
                        if !fg.is_null() && fg != bar && fg != mask {
                            let mut r: RECT = zeroed();
                            if GetWindowRect(fg, &mut r) != 0 {
                                ctx.mouse_down = true;
                                ctx.drag_moved = false;
                                ctx.dragging_hwnd = fg as isize;
                                ctx.initial_rect = r;
                                ctx.active_zone = None;
                                ctx.displays = query_displays();
                            }
                        }
                    }
                    WM_MOUSEMOVE if ctx.mouse_down && ctx.dragging_hwnd != 0 => {
                        let fg = ctx.dragging_hwnd as HWND;
                        let mut r: RECT = zeroed();
                        if GetWindowRect(fg, &mut r) != 0
                            && ((r.left - ctx.initial_rect.left).abs() > 8 || (r.top - ctx.initial_rect.top).abs() > 8)
                        {
                            ctx.drag_moved = true;
                        }
                        if ctx.drag_moved {
                            let pt: POINT = info.pt;
                            if let Some(d) = ctx.displays.iter().find(|d| {
                                pt.x >= d.bounds.x && pt.x < d.bounds.x + d.bounds.width && pt.y >= d.bounds.y && pt.y < d.bounds.y + d.bounds.height
                            }) {
                                let wa = d.work_area;
                                // Top trigger band (top 96 px of monitor work area) selects across favorite zones.
                                let bar = ctx.bar_hwnd.load(Ordering::Relaxed) as HWND;
                                let mask = ctx.mask_hwnd.load(Ordering::Relaxed) as HWND;
                                let bw = 540.min(wa.width - 40);
                                let bx = wa.x + (wa.width - bw) / 2;
                                let by = wa.y + 8;
                                if !bar.is_null() {
                                    let _ = SetWindowPos(bar, HWND_TOPMOST, bx, by, bw, 44, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                                }
                                if pt.y >= by && pt.y <= by + 72 && pt.x >= bx && pt.x <= bx + bw {
                                    let fav = ctx.config.favorites[0];
                                    let zones = layout_zones(fav, wa);
                                    let seg = ((pt.x - bx) * zones.len() as i32 / bw.max(1)).clamp(0, zones.len() as i32 - 1) as usize;
                                    let target = zones[seg];
                                    ctx.active_zone = Some((ctx.dragging_hwnd, target));
                                    if !mask.is_null() {
                                        let _ = SetWindowPos(mask, HWND_TOPMOST, target.x, target.y, target.width, target.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                                    }
                                } else {
                                    ctx.active_zone = None;
                                    if !mask.is_null() {
                                        let _ = ShowWindow(mask, SW_HIDE);
                                    }
                                }
                            }
                        }
                    }
                    WM_LBUTTONUP => {
                        let snap = ctx.active_zone.take();
                        ctx.mouse_down = false;
                        ctx.drag_moved = false;
                        ctx.dragging_hwnd = 0;
                        let bar = ctx.bar_hwnd.load(Ordering::Relaxed) as HWND;
                        let mask = ctx.mask_hwnd.load(Ordering::Relaxed) as HWND;
                        if !bar.is_null() { let _ = ShowWindow(bar, SW_HIDE); }
                        if !mask.is_null() { let _ = ShowWindow(mask, SW_HIDE); }
                        if let Some((hwnd_raw, target)) = snap {
                            let _ = snap_window_to_rect(hwnd_raw as usize, target);
                        }
                    }
                    _ => {}
                }
            }
            CallNextHookEx(null_mut(), code, wp, lp)
        }
    }

    pub struct MultiFrameHookManager {
        running: Arc<AtomicBool>,
        tid: Arc<AtomicU32>,
        join: Option<JoinHandle<()>>,
        enabled: bool,
    }

    impl MultiFrameHookManager {
        pub fn new(config: MultiFrameConfig) -> Self {
            let enabled = config.enabled;
            let mut mgr = Self {
                running: Arc::new(AtomicBool::new(false)),
                tid: Arc::new(AtomicU32::new(0)),
                join: None,
                enabled: false,
            };
            if enabled {
                mgr.reload(config);
            }
            mgr
        }

        pub fn reload(&mut self, config: MultiFrameConfig) {
            if let Ok(mut g) = DRAG_CTX.lock() && let Some(ctx) = g.as_mut() {
                ctx.config = config.clone();
            }
            if config.enabled == self.enabled && (config.enabled == self.join.is_some()) {
                return;
            }
            self.stop();
            self.enabled = config.enabled;
            if !config.enabled {
                return;
            }
            self.running.store(true, Ordering::Release);
            let running = Arc::clone(&self.running);
            let tid_slot = Arc::clone(&self.tid);
            tid_slot.store(0, Ordering::Release);

            self.join = thread::Builder::new()
                .name("asusdisplay-multiframe".into())
                .spawn(move || unsafe {
                    let tid = GetCurrentThreadId();
                    let bar_cls: Vec<u16> = "AsusDisplayMFBar".encode_utf16().chain([0]).collect();
                    let mask_cls: Vec<u16> = "AsusDisplayMFMask".encode_utf16().chain([0]).collect();
                    let mut wc: WNDCLASSW = zeroed();
                    wc.lpfnWndProc = Some(bar_proc);
                    wc.hbrBackground = CreateSolidBrush(0x002E_1D1F);
                    wc.lpszClassName = bar_cls.as_ptr();
                    RegisterClassW(&wc);

                    let mut mwc: WNDCLASSW = zeroed();
                    mwc.lpfnWndProc = Some(mask_proc);
                    mwc.hbrBackground = CreateSolidBrush(0x00E7_A7C4);
                    mwc.lpszClassName = mask_cls.as_ptr();
                    RegisterClassW(&mwc);

                    let bar = CreateWindowExW(
                        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                        bar_cls.as_ptr(), null(), WS_POPUP, 0, 0, 500, 44, null_mut(), null_mut(), null_mut(), null(),
                    );
                    let mask = CreateWindowExW(
                        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                        mask_cls.as_ptr(), null(), WS_POPUP, 0, 0, 100, 100, null_mut(), null_mut(), null_mut(), null(),
                    );
                    if !bar.is_null() { SetLayeredWindowAttributes(bar, 0, 225, LWA_ALPHA); }
                    if !mask.is_null() { SetLayeredWindowAttributes(mask, 0, 95, LWA_ALPHA); }

                    if let Ok(mut g) = DRAG_CTX.lock() {
                        *g = Some(DragCtx {
                            config,
                            dragging_hwnd: 0,
                            initial_rect: zeroed(),
                            drag_moved: false,
                            mouse_down: false,
                            displays: Vec::new(),
                            active_zone: None,
                            bar_hwnd: AtomicIsize::new(bar as isize),
                            mask_hwnd: AtomicIsize::new(mask as isize),
                        });
                    }

                    let hook = SetWindowsHookExW(WH_MOUSE_LL, Some(mouse_hook_proc), null_mut(), 0);
                    tid_slot.store(tid, Ordering::Release);
                    let mut msg: MSG = zeroed();
                    while running.load(Ordering::Acquire) && GetMessageW(&mut msg, null_mut(), 0, 0) > 0 {
                        TranslateMessage(&msg);
                        DispatchMessageW(&msg);
                    }
                    if !hook.is_null() {
                        UnhookWindowsHookEx(hook);
                    }
                    if let Ok(mut g) = DRAG_CTX.lock() {
                        *g = None;
                    }
                    if !bar.is_null() { DestroyWindow(bar); }
                    if !mask.is_null() { DestroyWindow(mask); }
                    tid_slot.store(0, Ordering::Release);
                })
                .ok();
        }

        pub fn stop(&mut self) {
            self.running.store(false, Ordering::Release);
            self.enabled = false;
            let tid = self.tid.load(Ordering::Acquire);
            if tid != 0 {
                unsafe { PostThreadMessageW(tid, WM_QUIT, 0, 0) };
            }
            if let Some(join) = self.join.take() {
                let _ = join.join();
            }
        }
    }

    impl Drop for MultiFrameHookManager {
        fn drop(&mut self) {
            self.stop();
        }
    }
}

#[cfg(not(windows))]
mod platform {
    use asusdisplay::multiframe::MultiFrameConfig;
    use asusdisplay::os_controls::DisplayOsInfo;

    pub fn flash_monitor_numbers(_displays: Vec<DisplayOsInfo>) {}

    pub struct MultiFrameHookManager;
    impl MultiFrameHookManager {
        pub fn new(_: MultiFrameConfig) -> Self { Self }
        pub fn reload(&mut self, _: MultiFrameConfig) {}
        pub fn stop(&mut self) {}
    }
}

pub use platform::{MultiFrameHookManager, flash_monitor_numbers};

#[allow(dead_code)]
pub fn has_displays_for_identify(displays: &[DisplayOsInfo]) -> bool {
    !displays.is_empty()
}
