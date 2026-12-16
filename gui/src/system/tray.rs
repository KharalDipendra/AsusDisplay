//! Unified system tray icon & menu (`ksni` on Linux, `tray-icon` on Windows) with snapshot diffing.

use asusdisplay::hotkeys_config::HotkeyAction;

use crate::worker::MonitorInfo;

#[derive(Debug, Clone)]
pub enum TrayAction {
    ToggleWindow, ShowWindow { monitor: Option<usize>, page: Option<String> }, SelectMonitor(usize),
    Write { key: &'static str, input: String }, StepBrightness(i16), ApplyProfile(String),
    SetLightBarPower(bool), SetLightBarBrightness(u8), HotkeyTriggered(HotkeyAction), OsdOperate(u16),
    Standby, Refresh, Quit,
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct TrayStateSnapshot {
    pub monitors: Vec<MonitorInfo>, pub active_monitor: usize, pub model_name: String, pub connector: String,
    pub is_oled: bool, pub brightness: Option<u16>, pub brightness_max: u16, pub contrast: Option<u16>,
    pub current_mode: Option<String>, pub available_modes: Vec<(String, String)>,
    pub current_hdr: Option<String>, pub available_hdr: Vec<(String, String)>,
    pub current_input: Option<String>, pub available_inputs: Vec<(String, String)>,
    pub profiles: Vec<String>, pub lightbar_connected: bool, pub lightbar_on: bool, pub window_visible: bool,
}

#[inline]
fn eff_max(max: u16) -> u32 { u32::from(if max == 0 { 100 } else { max }) }
pub(crate) fn brightness_pct(raw: u16, max: u16) -> u16 { let m = eff_max(max); ((u32::from(raw) * 100 + m / 2) / m).min(100) as u16 }
pub(crate) fn pct_to_raw(pct: u16, max: u16) -> u16 { ((u32::from(pct.min(100)) * eff_max(max) + 50) / 100) as u16 }
fn step_delta_pct(pct: i16, max: u16) -> i16 { let mag = ((i32::from(pct.abs()) * eff_max(max) as i32 + 50) / 100).max(1) as i16; if pct < 0 { -mag } else { mag } }

enum MenuEntry { Label(String), Separator, Item(String, TrayAction), Check(String, bool, TrayAction), Radio(usize, Vec<(String, TrayAction)>), Submenu(String, Vec<MenuEntry>) }

fn monitor_title(m: &str, c: &str, tag: &str) -> String { if c.is_empty() { format!("ASUS {m}{tag}") } else { format!("ASUS {m}{tag} ({c})") } }

fn format_header(s: &TrayStateSnapshot) -> String {
    if s.model_name.is_empty() { return "AsusDisplay — No monitor detected".into(); }
    let bright = s.brightness.map_or_else(|| "--".into(), |b| format!("{}%", brightness_pct(b, s.brightness_max)));
    format!("{} — Brightness: {bright}", monitor_title(&s.model_name, &s.connector, if s.is_oled { " OLED" } else { "" }))
}

fn format_tooltip(s: &TrayStateSnapshot) -> String {
    if s.model_name.is_empty() { return if s.window_visible { "AsusDisplay (Window Open)" } else { "AsusDisplay (Background)" }.into(); }
    let mut parts = vec![monitor_title(&s.model_name, &s.connector, if s.is_oled { " [OLED]" } else { "" })];
    if let Some(b) = s.brightness { parts.push(format!("Brightness: {}%", brightness_pct(b, s.brightness_max))); }
    if let Some(c) = s.contrast { parts.push(format!("Contrast: {c}%")); }
    if let Some(cur) = &s.current_mode && let Some((_, n)) = s.available_modes.iter().find(|(v, _)| v == cur) { parts.push(format!("Mode: {n}")); }
    parts.join(" | ")
}

fn choice_sub(label: &str, key: &'static str, cur: Option<&String>, opts: &[(String, String)]) -> Option<MenuEntry> {
    if opts.is_empty() { return None; }
    let sel = cur.and_then(|c| opts.iter().position(|(v, _)| v == c)).unwrap_or(0);
    Some(MenuEntry::Submenu(label.into(), vec![MenuEntry::Radio(sel, opts.iter().map(|(v, n)| (n.clone(), TrayAction::Write { key, input: v.clone() })).collect())]))
}

fn build_menu(s: &TrayStateSnapshot) -> Vec<MenuEntry> {
    let mut out = vec![MenuEntry::Label(format_header(s)), MenuEntry::Item("Open / Hide AsusDisplay".into(), TrayAction::ToggleWindow), MenuEntry::Separator];
    if s.monitors.len() > 1 {
        let items = s.monitors.iter().enumerate().map(|(i, m)| (if m.connector.is_empty() { m.model_name.clone() } else { format!("{} ({})", m.model_name, m.connector) }, TrayAction::SelectMonitor(i))).collect();
        out.push(MenuEntry::Submenu("Select Monitor".into(), vec![MenuEntry::Radio(s.active_monitor, items)]));
    }
    let cur_pct = s.brightness.map(|b| brightness_pct(b, s.brightness_max));
    let mut bright: Vec<MenuEntry> = [100u16, 80, 60, 40, 20, 0].into_iter().map(|p| MenuEntry::Check(format!("{p}%"), cur_pct == Some(p), TrayAction::Write { key: "brightness", input: pct_to_raw(p, s.brightness_max).to_string() })).collect();
    bright.extend([MenuEntry::Separator, MenuEntry::Item("+10%".into(), TrayAction::StepBrightness(step_delta_pct(10, s.brightness_max))), MenuEntry::Item("-10%".into(), TrayAction::StepBrightness(step_delta_pct(-10, s.brightness_max)))]);
    out.push(MenuEntry::Submenu("Brightness".into(), bright));
    out.extend(choice_sub("Picture Mode", "mode", s.current_mode.as_ref(), &s.available_modes));
    out.extend(choice_sub("HDR Mode", "hdr", s.current_hdr.as_ref(), &s.available_hdr));
    out.extend(choice_sub("Input Source", "input", s.current_input.as_ref(), &s.available_inputs));
    if !s.profiles.is_empty() { out.push(MenuEntry::Submenu("Saved Profiles".into(), s.profiles.iter().map(|n| MenuEntry::Item(n.clone(), TrayAction::ApplyProfile(n.clone()))).collect())); }
    if s.lightbar_connected {
        let mut lb = vec![MenuEntry::Check("Light Bar Power".into(), s.lightbar_on, TrayAction::SetLightBarPower(!s.lightbar_on)), MenuEntry::Separator];
        lb.extend([100u8, 50, 10].map(|l| MenuEntry::Item(format!("{l}%"), TrayAction::SetLightBarBrightness(l))));
        out.push(MenuEntry::Submenu("Light Bar".into(), lb));
    }
    out.push(MenuEntry::Separator);
    if !s.model_name.is_empty() { out.push(MenuEntry::Item("Screen Standby".into(), TrayAction::Standby)); }
    out.extend([MenuEntry::Item("Rescan Monitors".into(), TrayAction::Refresh), MenuEntry::Item("Quit AsusDisplay".into(), TrayAction::Quit)]);
    out
}

#[cfg(target_os = "linux")]
mod platform {
    use std::sync::{Mutex, OnceLock};
    use async_channel::Sender;
    use ksni::blocking::{Handle, TrayMethods};
    use ksni::menu::{CheckmarkItem, MenuItem, RadioGroup, RadioItem, StandardItem, SubMenu};
    use super::{MenuEntry, TrayAction, TrayStateSnapshot, brightness_pct, build_menu, format_tooltip, step_delta_pct};

    fn cached_pixmaps() -> Vec<ksni::Icon> {
        static PIXMAPS: OnceLock<Vec<ksni::Icon>> = OnceLock::new();
        PIXMAPS.get_or_init(|| [32u32, 64].into_iter().map(|sz| {
            let mut data = crate::theme::assets::app_icon(sz).into_raw();
            for px in data.as_chunks_mut::<4>().0 { px.rotate_right(1); }
            ksni::Icon { width: sz as i32, height: sz as i32, data }
        }).collect()).clone()
    }

    fn to_ksni(entries: Vec<MenuEntry>) -> Vec<MenuItem<LinuxTray>> {
        entries.into_iter().map(|e| match e {
            MenuEntry::Label(label) => StandardItem { label, enabled: false, ..Default::default() }.into(),
            MenuEntry::Separator => MenuItem::Separator,
            MenuEntry::Item(label, act) => StandardItem { label, activate: Box::new(move |t: &mut LinuxTray| { let _ = t.action_tx.try_send(act.clone()); }), ..Default::default() }.into(),
            MenuEntry::Check(label, checked, act) => CheckmarkItem { label, checked, activate: Box::new(move |t: &mut LinuxTray| { let _ = t.action_tx.try_send(act.clone()); }), ..Default::default() }.into(),
            MenuEntry::Radio(selected, items) => {
                let acts: Vec<TrayAction> = items.iter().map(|(_, a)| a.clone()).collect();
                let options = items.into_iter().map(|(label, _)| RadioItem { label, ..Default::default() }).collect();
                RadioGroup { selected, options, select: Box::new(move |t: &mut LinuxTray, i| if let Some(a) = acts.get(i) { let _ = t.action_tx.try_send(a.clone()); }) }.into()
            }
            MenuEntry::Submenu(label, children) => SubMenu { label, submenu: to_ksni(children), ..Default::default() }.into(),
        }).collect()
    }

    pub(super) struct LinuxTray { pub(super) snapshot: TrayStateSnapshot, pub(super) action_tx: Sender<TrayAction> }
    impl ksni::Tray for LinuxTray {
        fn id(&self) -> String { "asusdisplay".into() }
        fn icon_name(&self) -> String { String::new() }
        fn icon_pixmap(&self) -> Vec<ksni::Icon> { cached_pixmaps() }
        fn title(&self) -> String {
            if self.snapshot.model_name.is_empty() { "AsusDisplay".into() }
            else if let Some(b) = self.snapshot.brightness { format!("ASUS {} — {}%", self.snapshot.model_name, brightness_pct(b, self.snapshot.brightness_max)) }
            else { format!("ASUS {}", self.snapshot.model_name) }
        }
        fn tool_tip(&self) -> ksni::ToolTip {
            let title = if self.snapshot.model_name.is_empty() { "AsusDisplay".into() } else { format!("ASUS {}", self.snapshot.model_name) };
            ksni::ToolTip { icon_name: "video-display".into(), icon_pixmap: Vec::new(), title, description: format_tooltip(&self.snapshot) }
        }
        fn activate(&mut self, _: i32, _: i32) { let _ = self.action_tx.try_send(TrayAction::ToggleWindow); }
        fn scroll(&mut self, d: i32, _: ksni::Orientation) { let _ = self.action_tx.try_send(TrayAction::StepBrightness(step_delta_pct(if d > 0 { 5 } else { -5 }, self.snapshot.brightness_max))); }
        fn menu(&self) -> Vec<MenuItem<Self>> { to_ksni(build_menu(&self.snapshot)) }
    }

    pub struct SystemTrayHandle { handle: Handle<LinuxTray>, last: Mutex<TrayStateSnapshot> }
    impl SystemTrayHandle {
        pub fn spawn(action_tx: Sender<TrayAction>) -> Option<Self> {
            let snap = TrayStateSnapshot::default();
            Some(Self { handle: LinuxTray { snapshot: snap.clone(), action_tx }.assume_sni_available(true).spawn().ok()?, last: Mutex::new(snap) })
        }
        pub fn update(&self, snapshot: TrayStateSnapshot) {
            if let Ok(mut prev) = self.last.lock() { if *prev == snapshot { return; } *prev = snapshot.clone(); }
            self.handle.update(|tray| tray.snapshot = snapshot);
        }
    }
}

#[cfg(windows)]
mod platform {
    use std::collections::HashMap;
    use std::sync::{Arc, Mutex};
    use async_channel::Sender;
    use tray_icon::menu::{CheckMenuItem, IsMenuItem, Menu, MenuEvent, MenuItem, PredefinedMenuItem, Submenu};
    use tray_icon::{Icon, MouseButton, MouseButtonState, TrayIcon, TrayIconBuilder, TrayIconEvent};
    use super::{MenuEntry, TrayAction, TrayStateSnapshot, build_menu, format_tooltip};

    trait Container { fn push(&self, item: &dyn IsMenuItem); }
    impl Container for Menu { fn push(&self, item: &dyn IsMenuItem) { let _ = self.append(item); } }
    impl Container for Submenu { fn push(&self, item: &dyn IsMenuItem) { let _ = self.append(item); } }

    fn alloc_id(map: &mut HashMap<String, TrayAction>, next: &mut u32, act: TrayAction) -> String {
        let id = next.to_string(); *next += 1; map.insert(id.clone(), act); id
    }

    fn populate(target: &impl Container, entries: Vec<MenuEntry>, map: &mut HashMap<String, TrayAction>, next: &mut u32) {
        for e in entries {
            match e {
                MenuEntry::Label(l) => target.push(&MenuItem::new(l, false, None)),
                MenuEntry::Separator => target.push(&PredefinedMenuItem::separator()),
                MenuEntry::Item(l, a) => target.push(&MenuItem::with_id(alloc_id(map, next, a), l, true, None)),
                MenuEntry::Check(l, c, a) => target.push(&CheckMenuItem::with_id(alloc_id(map, next, a), l, true, c, None)),
                MenuEntry::Radio(sel, items) => for (i, (l, a)) in items.into_iter().enumerate() { target.push(&CheckMenuItem::with_id(alloc_id(map, next, a), l, true, i == sel, None)); },
                MenuEntry::Submenu(l, kids) => { let sub = Submenu::new(l, true); populate(&sub, kids, map, next); target.push(&sub); }
            }
        }
    }

    fn build_win_menu(snap: &TrayStateSnapshot) -> (Menu, HashMap<String, TrayAction>) {
        let (menu, mut map, mut next) = (Menu::new(), HashMap::new(), 0u32);
        populate(&menu, build_menu(snap), &mut map, &mut next); (menu, map)
    }

    pub struct SystemTrayHandle { tray: TrayIcon, actions: Arc<Mutex<HashMap<String, TrayAction>>>, last: Mutex<TrayStateSnapshot> }
    impl SystemTrayHandle {
        pub fn spawn(action_tx: Sender<TrayAction>) -> Option<Self> {
            let (icon, snap) = (Icon::from_rgba(crate::theme::assets::app_icon(32).into_raw(), 32, 32).ok()?, TrayStateSnapshot::default());
            let (menu, map) = build_win_menu(&snap);
            let (actions, click_tx) = (Arc::new(Mutex::new(map)), action_tx.clone());
            TrayIconEvent::set_event_handler(Some(move |ev: TrayIconEvent| if let TrayIconEvent::Click { button: MouseButton::Left, button_state: MouseButtonState::Up, .. } = ev { let _ = click_tx.try_send(TrayAction::ToggleWindow); }));
            let action_map = Arc::clone(&actions);
            MenuEvent::set_event_handler(Some(move |ev: MenuEvent| if let Some(act) = action_map.lock().ok().and_then(|m| m.get(ev.id().as_ref()).cloned()) { let _ = action_tx.try_send(act); }));
            let tray = TrayIconBuilder::new().with_id("asusdisplay").with_tooltip("AsusDisplay").with_icon(icon).with_menu(Box::new(menu)).with_menu_on_left_click(false).build().ok()?;
            Some(Self { tray, actions, last: Mutex::new(snap) })
        }
        pub fn update(&self, snapshot: TrayStateSnapshot) {
            if let Ok(mut prev) = self.last.lock() { if *prev == snapshot { return; } *prev = snapshot.clone(); }
            let (menu, map) = build_win_menu(&snapshot);
            if let Ok(mut g) = self.actions.lock() { *g = map; }
            self.tray.set_menu(Some(Box::new(menu))); let _ = self.tray.set_tooltip(Some(format_tooltip(&snapshot)));
        }
    }
}

pub use platform::SystemTrayHandle;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn proart_brightness_scaling_and_snapshot_equality() {
        assert_eq!((brightness_pct(50, 100), pct_to_raw(50, 100), brightness_pct(200, 400), pct_to_raw(50, 400), pct_to_raw(80, 400), step_delta_pct(10, 400), step_delta_pct(-10, 100)), (50, 50, 50, 200, 320, 40, -10));
        let a = TrayStateSnapshot { model_name: "PA32UCX".into(), brightness: Some(200), brightness_max: 400, ..Default::default() };
        assert_eq!(a, a.clone());
        assert!(format_header(&a).contains("50%") && format_tooltip(&a).contains("Brightness: 50%") && !build_menu(&a).is_empty());
    }

    #[cfg(target_os = "linux")]
    #[test]
    fn linux_tray_icon_name_is_empty() {
        use ksni::Tray;
        let (tx, _rx) = async_channel::unbounded();
        assert!(platform::LinuxTray { snapshot: TrayStateSnapshot::default(), action_tx: tx }.icon_name().is_empty());
    }
}
