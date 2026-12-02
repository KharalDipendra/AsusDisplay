#[cfg(windows)]
mod platform {
    use std::mem::zeroed;
    use std::ptr::null_mut;
    use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
    use std::sync::{Arc, Mutex, mpsc::Sender};
    use std::thread::{self, JoinHandle};

    use asusdisplay::hotkeys_config::{HotkeyAction, HotkeyConfig, KeyCombo};
    use windows_sys::Win32::System::Threading::GetCurrentThreadId;
    use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
        MOD_ALT, MOD_CONTROL, MOD_NOREPEAT, MOD_SHIFT, RegisterHotKey, UnregisterHotKey, VK_BACK,
        VK_DOWN, VK_F1, VK_LEFT, VK_NEXT, VK_PRIOR, VK_RETURN, VK_RIGHT, VK_SPACE, VK_TAB, VK_UP,
    };
    use windows_sys::Win32::UI::WindowsAndMessaging::{
        GetMessageW, MSG, PostThreadMessageW, WM_APP, WM_HOTKEY, WM_QUIT,
    };

    use crate::tray::TrayAction;

    const WM_RELOAD_HOTKEYS: u32 = WM_APP + 1;
    const ID_BINDING_BASE: i32 = 100;
    const ID_EZ_NAV_BASE: i32 = 1000;

    fn combo_to_vk(combo: &KeyCombo) -> Option<(u32, u32)> {
        let mut mods = MOD_NOREPEAT;
        if combo.ctrl { mods |= MOD_CONTROL; }
        if combo.alt { mods |= MOD_ALT; }
        if combo.shift { mods |= MOD_SHIFT; }
        if mods == MOD_NOREPEAT {
            return None;
        }
        let vk = match combo.key.as_str() {
            "Up" => u32::from(VK_UP),
            "Down" => u32::from(VK_DOWN),
            "Left" => u32::from(VK_LEFT),
            "Right" => u32::from(VK_RIGHT),
            "Enter" => u32::from(VK_RETURN),
            "Backspace" => u32::from(VK_BACK),
            "Space" => u32::from(VK_SPACE),
            "Tab" => u32::from(VK_TAB),
            "PageUp" => u32::from(VK_PRIOR),
            "PageDown" => u32::from(VK_NEXT),
            s if s.len() == 1 => {
                let b = s.as_bytes()[0].to_ascii_uppercase();
                if b.is_ascii_alphanumeric() { u32::from(b) } else { return None; }
            }
            s if s.starts_with('F') => {
                let n = s[1..].parse::<u32>().ok()?;
                if (1..=12).contains(&n) { u32::from(VK_F1) + (n - 1) } else { return None; }
            }
            _ => return None,
        };
        Some((mods, vk))
    }

    pub struct HotkeyManager {
        action_tx: Sender<TrayAction>,
        config: Arc<Mutex<HotkeyConfig>>,
        thread_id: Arc<AtomicU32>,
        running: Arc<AtomicBool>,
        join: Option<JoinHandle<()>>,
    }

    impl HotkeyManager {
        pub fn new(config: HotkeyConfig, action_tx: Sender<TrayAction>) -> Self {
            let enabled = config.enabled;
            let mut mgr = Self {
                action_tx,
                config: Arc::new(Mutex::new(config)),
                thread_id: Arc::new(AtomicU32::new(0)),
                running: Arc::new(AtomicBool::new(false)),
                join: None,
            };
            if enabled {
                mgr.start();
            }
            mgr
        }

        #[allow(dead_code)]
        pub fn set_enabled(&mut self, enabled: bool) {
            if let Ok(mut c) = self.config.lock() {
                c.enabled = enabled;
            }
            if enabled && self.join.is_none() {
                self.start();
            } else if !enabled && self.join.is_some() {
                self.stop();
            }
        }

        pub fn reload(&mut self, cfg: HotkeyConfig) {
            let enabled = cfg.enabled;
            if let Ok(mut c) = self.config.lock() {
                *c = cfg;
            }
            if !enabled {
                self.stop();
                return;
            }
            if self.join.is_none() {
                self.start();
            } else {
                let tid = self.thread_id.load(Ordering::Acquire);
                if tid != 0 {
                    unsafe { PostThreadMessageW(tid, WM_RELOAD_HOTKEYS, 0, 0) };
                }
            }
        }

        fn start(&mut self) {
            let tx = self.action_tx.clone();
            let cfg_slot = Arc::clone(&self.config);
            let tid_slot = Arc::clone(&self.thread_id);
            let running = Arc::clone(&self.running);
            tid_slot.store(0, Ordering::Release);
            running.store(true, Ordering::Release);

            let handle = thread::Builder::new()
                .name("asusdisplay-hotkeys".into())
                .spawn(move || unsafe {
                    let tid = GetCurrentThreadId();
                    let mut msg: MSG = zeroed();
                    tid_slot.store(tid, Ordering::Release);

                    let mut registered: Vec<(i32, HotkeyAction)> = Vec::new();
                    let mut ez_nav_active = false;

                    let register_all = |registered: &mut Vec<(i32, HotkeyAction)>, cfg: &HotkeyConfig| {
                        for &(id, _) in registered.iter() {
                            let _ = UnregisterHotKey(null_mut(), id);
                        }
                        registered.clear();
                        for (i, b) in cfg.bindings.iter().enumerate() {
                            if !b.enabled { continue; }
                            if let Some((mods, vk)) = combo_to_vk(&b.combo) {
                                let id = ID_BINDING_BASE + i as i32;
                                if RegisterHotKey(null_mut(), id, mods, vk) != 0 {
                                    registered.push((id, b.action));
                                }
                            }
                        }
                    };

                    let set_ez_nav = |active: bool| {
                        let nav = [
                            (ID_EZ_NAV_BASE, u32::from(VK_UP)),
                            (ID_EZ_NAV_BASE + 1, u32::from(VK_DOWN)),
                            (ID_EZ_NAV_BASE + 2, u32::from(VK_LEFT)),
                            (ID_EZ_NAV_BASE + 3, u32::from(VK_RIGHT)),
                            (ID_EZ_NAV_BASE + 4, u32::from(VK_RETURN)),
                            (ID_EZ_NAV_BASE + 5, u32::from(VK_BACK)),
                        ];
                        for (id, vk) in nav {
                            if active {
                                let _ = RegisterHotKey(null_mut(), id, MOD_CONTROL, vk);
                            } else {
                                let _ = UnregisterHotKey(null_mut(), id);
                            }
                        }
                    };

                    if let Ok(cfg) = cfg_slot.lock() {
                        register_all(&mut registered, &cfg);
                    }

                    while running.load(Ordering::Acquire) && GetMessageW(&mut msg, null_mut(), 0, 0) > 0 {
                        if msg.message == WM_RELOAD_HOTKEYS {
                            if let Ok(cfg) = cfg_slot.lock() {
                                register_all(&mut registered, &cfg);
                                if !cfg.ez_osd_nav_enabled && ez_nav_active {
                                    set_ez_nav(false);
                                    ez_nav_active = false;
                                }
                            }
                            continue;
                        }
                        if msg.message == WM_HOTKEY {
                            let id = msg.wParam as i32;
                            if (ID_EZ_NAV_BASE..ID_EZ_NAV_BASE + 6).contains(&id) {
                                let op = match id - ID_EZ_NAV_BASE {
                                    0 => 2, // Up
                                    1 => 3, // Down
                                    2 => 5, // Left
                                    3 => 4, // Right
                                    4 => 6, // Enter
                                    _ => 7, // Back
                                };
                                if tx.send(TrayAction::OsdOperate(op)).is_err() {
                                    break;
                                }
                                continue;
                            }
                            if let Some(&(_, action)) = registered.iter().find(|&&(rid, _)| rid == id) {
                                if action == HotkeyAction::EzOsdToggle
                                    && cfg_slot.lock().is_ok_and(|c| c.ez_osd_nav_enabled)
                                {
                                    ez_nav_active = !ez_nav_active;
                                    set_ez_nav(ez_nav_active);
                                }
                                if tx.send(TrayAction::HotkeyTriggered(action)).is_err() {
                                    break;
                                }
                            }
                        }
                    }

                    set_ez_nav(false);
                    for (id, _) in registered {
                        let _ = UnregisterHotKey(null_mut(), id);
                    }
                    tid_slot.store(0, Ordering::Release);
                })
                .ok();
            self.join = handle;
        }

        pub fn stop(&mut self) {
            self.running.store(false, Ordering::Release);
            let tid = self.thread_id.load(Ordering::Acquire);
            if tid != 0 {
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

#[cfg(target_os = "linux")]
mod platform {
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Arc, Mutex, mpsc::Sender};
    use std::thread::{self, JoinHandle};
    use std::time::Duration;

    use asusdisplay::hotkeys_config::{HotkeyAction, HotkeyConfig};
    use x11rb::connection::Connection;
    use x11rb::protocol::Event;
    use x11rb::protocol::xproto::{ConnectionExt, GrabMode, KeyButMask, ModMask};

    use crate::tray::TrayAction;

    fn keysym_for(key: &str) -> Option<u32> {
        Some(match key {
            "Up" => 0xFF52,
            "Down" => 0xFF54,
            "Left" => 0xFF51,
            "Right" => 0xFF53,
            "Enter" => 0xFF0D,
            "Backspace" => 0xFF08,
            "Space" => 0x0020,
            "Tab" => 0xFF09,
            "PageUp" => 0xFF55,
            "PageDown" => 0xFF56,
            s if s.len() == 1 => u32::from(s.as_bytes()[0].to_ascii_lowercase()),
            s if s.starts_with('F') => {
                let n = s[1..].parse::<u32>().ok()?;
                if (1..=12).contains(&n) { 0xFFBE + (n - 1) } else { return None; }
            }
            _ => return None,
        })
    }

    pub struct HotkeyManager {
        action_tx: Sender<TrayAction>,
        config: Arc<Mutex<HotkeyConfig>>,
        running: Arc<AtomicBool>,
        join: Option<JoinHandle<()>>,
    }

    impl HotkeyManager {
        pub fn new(config: HotkeyConfig, action_tx: Sender<TrayAction>) -> Self {
            let enabled = config.enabled;
            let mut mgr = Self {
                action_tx,
                config: Arc::new(Mutex::new(config)),
                running: Arc::new(AtomicBool::new(false)),
                join: None,
            };
            if enabled {
                mgr.start();
            }
            mgr
        }

        #[allow(dead_code)]
        pub fn set_enabled(&mut self, enabled: bool) {
            if let Ok(mut c) = self.config.lock() {
                c.enabled = enabled;
            }
            if enabled && self.join.is_none() {
                self.start();
            } else if !enabled && self.join.is_some() {
                self.stop();
            }
        }

        pub fn reload(&mut self, cfg: HotkeyConfig) {
            self.stop();
            let enabled = cfg.enabled;
            if let Ok(mut c) = self.config.lock() {
                *c = cfg;
            }
            if enabled {
                self.start();
            }
        }

        fn start(&mut self) {
            let Ok((conn, screen_num)) = x11rb::connect(None) else {
                // On pure Wayland without XWayland DISPLAY, users can bind `asusdisplay` CLI commands.
                return;
            };
            let tx = self.action_tx.clone();
            let cfg = self.config.lock().map(|c| c.clone()).unwrap_or_default();
            let running = Arc::clone(&self.running);
            running.store(true, Ordering::Release);

            self.join = thread::Builder::new()
                .name("asusdisplay-x11-hotkeys".into())
                .spawn(move || {
                    let setup = conn.setup();
                    let root = setup.roots[screen_num].root;
                    let min_kc = setup.min_keycode;
                    let max_kc = setup.max_keycode;
                    let Some(km) = conn.get_keyboard_mapping(min_kc, max_kc - min_kc + 1).ok().and_then(|c| c.reply().ok()) else {
                        return;
                    };
                    let per = km.keysyms_per_keycode as usize;
                    let find_kc = |sym: u32| -> Option<u8> {
                        for idx in 0..=(max_kc - min_kc) as usize {
                            let row = &km.keysyms[idx * per..(idx + 1) * per];
                            if row.contains(&sym) {
                                return Some(min_kc + idx as u8);
                            }
                        }
                        None
                    };

                    let mut grabbed: Vec<(u8, u16, HotkeyAction)> = Vec::new();
                    for b in &cfg.bindings {
                        if !b.enabled { continue; }
                        let Some(sym) = keysym_for(&b.combo.key) else { continue; };
                        let Some(kc) = find_kc(sym) else { continue; };
                        let mut mods = 0u16;
                        if b.combo.ctrl { mods |= u16::from(ModMask::CONTROL); }
                        if b.combo.alt { mods |= u16::from(ModMask::M1); }
                        if b.combo.shift { mods |= u16::from(ModMask::SHIFT); }
                        if mods == 0 { continue; }
                        for lock in [0u16, u16::from(ModMask::LOCK), u16::from(ModMask::M2), u16::from(ModMask::LOCK | ModMask::M2)] {
                            let _ = conn.grab_key(false, root, ModMask::from(mods | lock), kc, GrabMode::ASYNC, GrabMode::ASYNC);
                        }
                        grabbed.push((kc, mods, b.action));
                    }
                    let _ = conn.flush();

                    let mask_bits = u16::from(KeyButMask::CONTROL | KeyButMask::MOD1 | KeyButMask::SHIFT);
                    while running.load(Ordering::Acquire) {
                        match conn.poll_for_event() {
                            Ok(Some(Event::KeyPress(ev))) => {
                                let state = u16::from(ev.state) & mask_bits;
                                if let Some(&(_, _, act)) = grabbed.iter().find(|&&(kc, m, _)| kc == ev.detail && m == state)
                                    && tx.send(TrayAction::HotkeyTriggered(act)).is_err()
                                {
                                    break;
                                }
                            }
                            Ok(Some(_)) => {}
                            Ok(None) => thread::sleep(Duration::from_millis(25)),
                            Err(_) => break,
                        }
                    }
                    for (kc, _, _) in grabbed {
                        let _ = conn.ungrab_key(kc, root, ModMask::ANY);
                    }
                    let _ = conn.flush();
                })
                .ok();
        }

        pub fn stop(&mut self) {
            self.running.store(false, Ordering::Release);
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

#[cfg(not(any(windows, target_os = "linux")))]
mod platform {
    use super::*;
    pub struct HotkeyManager;
    impl HotkeyManager {
        pub fn new(_: HotkeyConfig, _: Sender<TrayAction>) -> Self { Self }
        #[allow(dead_code)]
        pub fn set_enabled(&mut self, _: bool) {}
        pub fn reload(&mut self, _: HotkeyConfig) {}
        pub fn stop(&mut self) {}
    }
}

pub use platform::HotkeyManager;

#[allow(dead_code)]
pub fn is_supported() -> bool {
    cfg!(any(windows, target_os = "linux"))
}
