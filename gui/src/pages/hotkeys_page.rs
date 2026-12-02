use std::rc::Rc;

use gpui::{AnyElement, Entity, IntoElement, ParentElement, SharedString, Styled, div, px};

use asusdisplay::hotkeys_config::{HotkeyConfig, KeyCombo, default_bindings};

use crate::app::{DaemonState, MainView, hint, on_daemon};
use crate::components::{Callback, Variant, button, card, dropdown, row, switch};

const KEY_CHOICES: [&str; 26] = [
    "Up", "Down", "Left", "Right", "0", "1", "2", "3", "4", "A", "B", "C", "E", "F", "H", "K",
    "M", "O", "P", "S", "U", "PageUp", "PageDown", "Space", "Tab", "Enter",
];

pub fn render(view_ref: &MainView, state: &DaemonState, view: &Entity<MainView>) -> Vec<AnyElement> {
    let d = &view_ref.daemon;
    let cfg = state.hotkeys_cfg.clone();

    let enabled = cfg.enabled;
    let under_cursor = cfg.target_under_cursor;
    let ez_nav = cfg.ez_osd_nav_enabled;
    let gamepad_on = cfg.gamepad_osd_enabled;

    let c1 = cfg.clone();
    let c2 = cfg.clone();
    let c3 = cfg.clone();
    let c4 = cfg.clone();

    let header_note = if cfg!(windows) {
        "Global hotkeys use Windows RegisterHotKey and navigate monitor OSD via VCP 0xEB."
    } else {
        "Works natively on X11; on Wayland bind `asusdisplay set ...` CLI commands to compositor keys."
    };

    let general = vec![
        row(
            "Enable global hotkeys",
            hint(header_note),
            switch("hk-enabled", enabled, false, on_daemon(d, move |st, cx| {
                let mut next = c1.clone();
                next.enabled = !enabled;
                st.update_hotkey_config(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "Target monitor under mouse cursor",
            hint("Applies hotkey changes to whichever monitor contains the cursor."),
            switch("hk-cursor", under_cursor, false, on_daemon(d, move |st, cx| {
                let mut next = c2.clone();
                next.target_under_cursor = !under_cursor;
                st.update_hotkey_config(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "EZ OSD keyboard navigation",
            hint("When OSD is opened with EZ OSD hotkey, Ctrl + Arrows / Enter / Backspace drives the monitor menu."),
            switch("hk-ez-nav", ez_nav, false, on_daemon(d, move |st, cx| {
                let mut next = c3.clone();
                next.ez_osd_nav_enabled = !ez_nav;
                st.update_hotkey_config(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "Gamepad EZ OSD control",
            hint("Press LB+RB+LT+RT on XInput/Linux controller, START to open OSD, D-pad/A/B to navigate."),
            switch("hk-gamepad", gamepad_on, false, on_daemon(d, move |st, cx| {
                let mut next = c4.clone();
                next.gamepad_osd_enabled = !gamepad_on;
                st.update_hotkey_config(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "Reset keybindings",
            None,
            button("hk-reset", "Reset Defaults", Variant::Normal, false, on_daemon(d, |st, cx| {
                let next = HotkeyConfig {
                    enabled: st.hotkeys_cfg.enabled,
                    ..Default::default()
                };
                st.update_hotkey_config(next, cx);
            })),
        )
        .into_any_element(),
    ];

    let key_opts: Vec<(String, String)> = KEY_CHOICES.iter().map(|k| ((*k).into(), (*k).into())).collect();
    let mut binding_rows = Vec::new();
    for (i, b) in cfg.bindings.iter().enumerate() {
        let action = b.action;
        let b_enabled = b.enabled;
        let combo = b.combo.clone();
        let conflict = cfg.find_conflict(action, &combo);
        let sub_hint = match conflict {
            Some(other) if b_enabled => Some((format!("Conflicts with {}", other.label()), crate::theme::love())),
            _ => hint(combo.format_label()),
        };

        let cfg_tog = cfg.clone();
        let cfg_ctrl = cfg.clone();
        let cfg_alt = cfg.clone();
        let cfg_sh = cfg.clone();
        let cfg_key = cfg.clone();

        let menu_id: SharedString = format!("hk-key-{i}").into();
        let open = view_ref.open_menu.as_ref() == Some(&menu_id);
        let toggle_menu: Callback<bool> = {
            let (view, menu_id) = (view.clone(), menu_id.clone());
            Rc::new(move |o, _, cx| {
                view.update(cx, |this, cx| {
                    this.open_menu = o.then(|| menu_id.clone());
                    cx.notify();
                });
            })
        };
        let pick_key: Callback<String> = {
            let d = d.clone();
            Rc::new(move |k: String, _, cx| {
                let mut next = cfg_key.clone();
                if let Some(item) = next.bindings.iter_mut().find(|x| x.action == action) {
                    item.combo = KeyCombo::new(item.combo.ctrl, item.combo.alt, item.combo.shift, &k);
                }
                d.update(cx, |st, cx| st.update_hotkey_config(next.clone(), cx));
            })
        };

        let controls = div()
            .flex()
            .flex_wrap()
            .items_center()
            .justify_end()
            .gap(px(6.))
            .child(button(("hk-c", i), "Ctrl", if combo.ctrl { Variant::Primary } else { Variant::Normal }, false, on_daemon(d, move |st, cx| {
                let mut next = cfg_ctrl.clone();
                if let Some(item) = next.bindings.iter_mut().find(|x| x.action == action) {
                    item.combo.ctrl = !item.combo.ctrl;
                }
                st.update_hotkey_config(next, cx);
            })))
            .child(button(("hk-a", i), "Alt", if combo.alt { Variant::Primary } else { Variant::Normal }, false, on_daemon(d, move |st, cx| {
                let mut next = cfg_alt.clone();
                if let Some(item) = next.bindings.iter_mut().find(|x| x.action == action) {
                    item.combo.alt = !item.combo.alt;
                }
                st.update_hotkey_config(next, cx);
            })))
            .child(button(("hk-s", i), "Shift", if combo.shift { Variant::Primary } else { Variant::Normal }, false, on_daemon(d, move |st, cx| {
                let mut next = cfg_sh.clone();
                if let Some(item) = next.bindings.iter_mut().find(|x| x.action == action) {
                    item.combo.shift = !item.combo.shift;
                }
                st.update_hotkey_config(next, cx);
            })))
            .child(dropdown(&format!("hk-dd-{i}"), &key_opts, Some(combo.key.as_str()), open, false, toggle_menu, pick_key))
            .child(switch(("hk-on", i), b_enabled, false, on_daemon(d, move |st, cx| {
                let mut next = cfg_tog.clone();
                if let Some(item) = next.bindings.iter_mut().find(|x| x.action == action) {
                    item.enabled = !b_enabled;
                }
                st.update_hotkey_config(next, cx);
            })));

        binding_rows.push(row(action.label(), sub_hint, controls).into_any_element());
    }

    let _ = default_bindings;
    vec![
        card("HotKeys & EZ OSD", general).into_any_element(),
        card("Action Bindings", binding_rows).into_any_element(),
    ]
}
