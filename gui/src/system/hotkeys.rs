//! Global keyboard shortcut manager (Win32 `RegisterHotKey` on Windows, X11 `GrabKey` on Linux).

use std::sync::{Arc, Mutex};
use asusdisplay::hotkeys_config::HotkeyConfig;
use async_channel::Sender;
use crate::system::tray::TrayAction;

pub struct HotkeyManager { action_tx: Sender<TrayAction>, config: Arc<Mutex<HotkeyConfig>>, inner: platform::Backend }
impl HotkeyManager {
    pub fn new(config: HotkeyConfig, action_tx: Sender<TrayAction>) -> Self {
        let on = config.enabled;
        let mut mgr = Self { action_tx, config: Arc::new(Mutex::new(config)), inner: platform::Backend::new() };
        if on { mgr.inner.start(&mgr.config, &mgr.action_tx); } mgr
    }
    pub fn reload(&mut self, cfg: HotkeyConfig) {
        let on = cfg.enabled;
        if let Ok(mut c) = self.config.lock() { *c = cfg; }
        if on { self.inner.reload(&self.config, &self.action_tx); } else { self.inner.stop(); }
    }
    pub fn stop(&mut self) { self.inner.stop(); }
}
impl Drop for HotkeyManager { fn drop(&mut self) { self.stop(); } }

#[cfg(windows)]
mod platform {
    use std::mem::zeroed;
    use std::ptr::null_mut;
    use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
    use std::sync::{Arc, Mutex, mpsc};
    use std::thread::{self, JoinHandle};
    use asusdisplay::hotkeys_config::{HotkeyAction, HotkeyConfig, KeyCombo};
    use async_channel::Sender;
    use windows_sys::Win32::System::Threading::GetCurrentThreadId;
    use windows_sys::Win32::UI::Input::KeyboardAndMouse::*;
    use windows_sys::Win32::UI::WindowsAndMessaging::*;
    use crate::system::tray::TrayAction;

    const WM_RELOAD_HOTKEYS: u32 = WM_APP + 1;
    const ID_BINDING_BASE: i32 = 100;
    const ID_EZ_NAV_BASE: i32 = 1000;

    pub(super) fn combo_to_vk(c: &KeyCombo) -> Option<(u32, u32)> {
        let mods = MOD_NOREPEAT | if c.ctrl { MOD_CONTROL } else { 0 } | if c.alt { MOD_ALT } else { 0 } | if c.shift { MOD_SHIFT } else { 0 };
        if mods == MOD_NOREPEAT { return None; }
        let vk = match c.key.trim().to_ascii_lowercase().as_str() {
            "up" | "arrowup" => u32::from(VK_UP), "down" | "arrowdown" => u32::from(VK_DOWN),
            "left" | "arrowleft" => u32::from(VK_LEFT), "right" | "arrowright" => u32::from(VK_RIGHT),
            "enter" | "return" => u32::from(VK_RETURN), "backspace" | "back" => u32::from(VK_BACK),
            "space" => u32::from(VK_SPACE), "tab" => u32::from(VK_TAB), "pageup" | "prior" => u32::from(VK_PRIOR), "pagedown" | "next" => u32::from(VK_NEXT),
            s if s.len() == 1 && s.as_bytes()[0].is_ascii_alphanumeric() => u32::from(s.as_bytes()[0].to_ascii_uppercase()),
            s if s.starts_with('f') => match s[1..].parse::<u32>().ok()? { n @ 1..=12 => u32::from(VK_F1) + (n - 1), _ => return None },
            _ => return None,
        };
        Some((mods, vk))
    }

    pub struct Backend { thread_id: Arc<AtomicU32>, running: Arc<AtomicBool>, join: Option<JoinHandle<()>> }
    impl Backend {
        pub fn new() -> Self { Self { thread_id: Arc::new(AtomicU32::new(0)), running: Arc::new(AtomicBool::new(false)), join: None } }
        pub fn reload(&mut self, cfg: &Arc<Mutex<HotkeyConfig>>, tx: &Sender<TrayAction>) {
            if self.join.is_none() { self.start(cfg, tx); } else { let tid = self.thread_id.load(Ordering::SeqCst); if tid != 0 { unsafe { PostThreadMessageW(tid, WM_RELOAD_HOTKEYS, 0, 0) }; } }
        }
        pub fn start(&mut self, cfg: &Arc<Mutex<HotkeyConfig>>, tx: &Sender<TrayAction>) {
            let (tx, cfg_slot, tid_slot, running, (rtx, rrx)) = (tx.clone(), Arc::clone(cfg), Arc::clone(&self.thread_id), Arc::clone(&self.running), mpsc::sync_channel::<u32>(1));
            tid_slot.store(0, Ordering::SeqCst); running.store(true, Ordering::SeqCst);
            self.join = thread::Builder::new().name("asusdisplay-hotkeys".into()).spawn(move || unsafe {
                let mut msg: MSG = zeroed(); PeekMessageW(&mut msg, null_mut(), 0, 0, PM_NOREMOVE);
                let tid = GetCurrentThreadId(); tid_slot.store(tid, Ordering::SeqCst); let _ = rtx.send(tid);
                let (mut reg, mut ez_nav): (Vec<(i32, HotkeyAction)>, bool) = (Vec::new(), false);
                let register_all = |reg: &mut Vec<(i32, HotkeyAction)>, c: &HotkeyConfig| {
                    for &(id, _) in reg.iter() { let _ = UnregisterHotKey(null_mut(), id); }
                    reg.clear();
                    for (i, b) in c.bindings.iter().enumerate().filter(|(_, b)| b.enabled) {
                        if let Some((m, vk)) = combo_to_vk(&b.combo) { let id = ID_BINDING_BASE + i as i32; if RegisterHotKey(null_mut(), id, m, vk) != 0 { reg.push((id, b.action)); } }
                    }
                };
                let set_ez = |on: bool| for (i, vk) in [VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_BACK].into_iter().enumerate() {
                    let id = ID_EZ_NAV_BASE + i as i32;
                    if on { let _ = RegisterHotKey(null_mut(), id, MOD_CONTROL, u32::from(vk)); } else { let _ = UnregisterHotKey(null_mut(), id); }
                };
                if let Ok(c) = cfg_slot.lock() { register_all(&mut reg, &c); }
                while running.load(Ordering::SeqCst) && GetMessageW(&mut msg, null_mut(), 0, 0) > 0 {
                    if msg.message == WM_RELOAD_HOTKEYS {
                        if let Ok(c) = cfg_slot.lock() { register_all(&mut reg, &c); if !c.ez_osd_nav_enabled && ez_nav { set_ez(false); ez_nav = false; } }
                    } else if msg.message == WM_HOTKEY {
                        let id = msg.wParam as i32;
                        if (ID_EZ_NAV_BASE..ID_EZ_NAV_BASE + 6).contains(&id) {
                            if tx.try_send(TrayAction::OsdOperate([2u16, 3, 5, 4, 6, 7][(id - ID_EZ_NAV_BASE) as usize])).is_err() { break; }
                        } else if let Some(&(_, act)) = reg.iter().find(|&&(rid, _)| rid == id) {
                            if act == HotkeyAction::EzOsdToggle && cfg_slot.lock().is_ok_and(|c| c.ez_osd_nav_enabled) { ez_nav = !ez_nav; set_ez(ez_nav); }
                            if tx.try_send(TrayAction::HotkeyTriggered(act)).is_err() { break; }
                        }
                    }
                }
                set_ez(false); for (id, _) in reg { let _ = UnregisterHotKey(null_mut(), id); }
                tid_slot.store(0, Ordering::SeqCst);
            }).ok();
            if self.join.is_some() { let _ = rrx.recv(); }
        }
        pub fn stop(&mut self) {
            self.running.store(false, Ordering::SeqCst);
            let tid = self.thread_id.load(Ordering::SeqCst);
            if tid != 0 { unsafe { PostThreadMessageW(tid, WM_QUIT, 0, 0) }; }
            if let Some(j) = self.join.take() { let _ = j.join(); }
        }
    }
}

#[cfg(target_os = "linux")]
mod platform {
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Arc, Mutex};
    use std::thread::{self, JoinHandle};
    use std::time::Duration;
    use asusdisplay::hotkeys_config::{HotkeyAction, HotkeyConfig};
    use async_channel::Sender;
    use x11rb::connection::Connection;
    use x11rb::protocol::Event;
    use x11rb::protocol::xproto::{ConnectionExt, GrabMode, KeyButMask, ModMask};
    use crate::system::tray::TrayAction;

    pub(super) fn keysym_for(key: &str) -> Option<u32> {
        Some(match key.trim().to_ascii_lowercase().as_str() {
            "up" | "arrowup" => 0xFF52, "down" | "arrowdown" => 0xFF54, "left" | "arrowleft" => 0xFF51, "right" | "arrowright" => 0xFF53,
            "enter" | "return" => 0xFF0D, "backspace" | "back" => 0xFF08, "space" => 0x0020, "tab" => 0xFF09, "pageup" | "prior" => 0xFF55, "pagedown" | "next" => 0xFF56,
            s if s.len() == 1 && s.as_bytes()[0].is_ascii_alphanumeric() => u32::from(s.as_bytes()[0]),
            s if s.starts_with('f') => match s[1..].parse::<u32>().ok()? { n @ 1..=12 => 0xFFBE + (n - 1), _ => return None },
            _ => return None,
        })
    }

    pub struct Backend { running: Arc<AtomicBool>, join: Option<JoinHandle<()>> }
    impl Backend {
        pub fn new() -> Self { Self { running: Arc::new(AtomicBool::new(false)), join: None } }
        pub fn reload(&mut self, cfg: &Arc<Mutex<HotkeyConfig>>, tx: &Sender<TrayAction>) { self.stop(); self.start(cfg, tx); }
        pub fn start(&mut self, cfg: &Arc<Mutex<HotkeyConfig>>, tx: &Sender<TrayAction>) {
            let Ok((conn, screen_num)) = x11rb::connect(None) else { return };
            let (tx, cfg, running) = (tx.clone(), cfg.lock().map(|c| c.clone()).unwrap_or_default(), Arc::clone(&self.running));
            running.store(true, Ordering::Release);
            self.join = thread::Builder::new().name("asusdisplay-x11-hotkeys".into()).spawn(move || {
                let setup = conn.setup();
                let Some(screen) = setup.roots.get(screen_num) else { return };
                let (root, min_kc, max_kc) = (screen.root, setup.min_keycode, setup.max_keycode);
                if max_kc < min_kc { return; }
                let count = u8::try_from(u16::from(max_kc - min_kc) + 1).unwrap_or(u8::MAX);
                let Some(km) = conn.get_keyboard_mapping(min_kc, count).ok().and_then(|c| c.reply().ok()) else { return };
                let per = km.keysyms_per_keycode as usize;
                if per == 0 { return; }
                let find_kc = |sym: u32| km.keysyms.chunks_exact(per).enumerate().find_map(|(i, row)| row.contains(&sym).then(|| u8::try_from(usize::from(min_kc) + i).ok()).flatten());
                let mut grabbed: Vec<(u8, u16, HotkeyAction)> = Vec::new();
                for b in cfg.bindings.iter().filter(|b| b.enabled) {
                    let Some(sym) = keysym_for(&b.combo.key) else { continue };
                    let Some(kc) = find_kc(sym) else { continue };
                    let mods = if b.combo.ctrl { u16::from(ModMask::CONTROL) } else { 0 } | if b.combo.alt { u16::from(ModMask::M1) } else { 0 } | if b.combo.shift { u16::from(ModMask::SHIFT) } else { 0 };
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
                            let st = u16::from(ev.state) & mask_bits;
                            if let Some(&(_, _, act)) = grabbed.iter().find(|&&(kc, m, _)| kc == ev.detail && m == st) && tx.try_send(TrayAction::HotkeyTriggered(act)).is_err() { break; }
                        }
                        Ok(Some(_)) => {} Ok(None) => thread::sleep(Duration::from_millis(25)), Err(_) => break,
                    }
                }
                for (kc, _, _) in grabbed { let _ = conn.ungrab_key(kc, root, ModMask::ANY); }
                let _ = conn.flush();
            }).ok();
        }
        pub fn stop(&mut self) { self.running.store(false, Ordering::Release); if let Some(j) = self.join.take() { let _ = j.join(); } }
    }
}

#[cfg(test)]
mod tests {
    #[cfg(windows)]
    #[test]
    fn windows_combo_maps_normalized_page_keys() {
        use asusdisplay::hotkeys_config::KeyCombo;
        use windows_sys::Win32::UI::Input::KeyboardAndMouse::{VK_F12, VK_NEXT, VK_PRIOR};
        assert_eq!((super::platform::combo_to_vk(&KeyCombo::new(true, true, false, "PageUp")).unwrap().1, super::platform::combo_to_vk(&KeyCombo::new(true, true, false, "pagedown")).unwrap().1, super::platform::combo_to_vk(&KeyCombo::new(true, false, false, "F12")).unwrap().1), (u32::from(VK_PRIOR), u32::from(VK_NEXT), u32::from(VK_F12)));
        assert!(super::platform::combo_to_vk(&KeyCombo::new(false, false, false, "A")).is_none());
    }

    #[cfg(target_os = "linux")]
    #[test]
    fn linux_keysym_maps_normalized_page_keys() {
        assert_eq!((super::platform::keysym_for("PageUp"), super::platform::keysym_for("pagedown"), super::platform::keysym_for("F12"), super::platform::keysym_for("unknown")), (Some(0xFF55), Some(0xFF56), Some(0xFFC9), None));
    }
}
