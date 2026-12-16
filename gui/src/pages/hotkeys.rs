//! Global keyboard shortcuts & EZ OSD navigation page with zero per-frame config cloning.

use asusdisplay::hotkeys_config::KeyCombo;
use gpui::{AnyElement, Entity, IntoElement, ParentElement, SharedString, Styled, prelude::FluentBuilder, px};

use crate::state::DaemonState;
use crate::ui::builders::{button_row, err_hint, hbox, hint, switch_row};
use crate::ui::components::{Variant, button, card, dropdown, row, switch};
use crate::ui::shell::{MainView, menu_toggle, on_daemon, on_daemon_val};

const KEY_CHOICES: [(&str, &str); 26] = [
    ("Up", "Up"), ("Down", "Down"), ("Left", "Left"), ("Right", "Right"), ("0", "0"), ("1", "1"), ("2", "2"), ("3", "3"), ("4", "4"),
    ("A", "A"), ("B", "B"), ("C", "C"), ("E", "E"), ("F", "F"), ("H", "H"), ("K", "K"), ("M", "M"), ("O", "O"), ("P", "P"),
    ("S", "S"), ("U", "U"), ("PageUp", "PageUp"), ("PageDown", "PageDown"), ("Space", "Space"), ("Tab", "Tab"), ("Enter", "Enter"),
];

pub fn render(vr: &MainView, state: &DaemonState, view: &Entity<MainView>) -> Vec<AnyElement> {
    let (d, cfg) = (&vr.daemon, &state.hotkeys_cfg);
    let (on, under_cursor, ez_nav, gamepad) = (cfg.enabled, cfg.target_under_cursor, cfg.ez_osd_nav_enabled, cfg.gamepad_osd_enabled);
    let header_note = if cfg!(windows) { "Trigger monitor actions and OSD navigation from anywhere using global keyboard shortcuts." } else { "Works natively on X11; on Wayland bind `asusdisplay` CLI commands in your compositor." };
    let general = vec![
        switch_row("hk-enabled", "Enable global hotkeys", hint(header_note), on, false, on_daemon(d, move |st, cx| st.mutate_hotkeys(|c| c.enabled = !on, cx))),
        switch_row("hk-cursor", "Target monitor under mouse cursor", hint("Applies hotkey changes to whichever monitor contains the cursor."), under_cursor, !on, on_daemon(d, move |st, cx| st.mutate_hotkeys(|c| c.target_under_cursor = !under_cursor, cx))),
        switch_row("hk-ez-nav", "EZ OSD keyboard navigation", hint("When OSD is opened with the EZ OSD hotkey, Ctrl + Arrows / Enter / Backspace drives the menu."), ez_nav, !on, on_daemon(d, move |st, cx| st.mutate_hotkeys(|c| c.ez_osd_nav_enabled = !ez_nav, cx))),
        switch_row("hk-gamepad", "Gamepad EZ OSD control", hint("Press LB+RB+LT+RT on a controller, START to open OSD, and D-pad/A/B to navigate."), gamepad, false, on_daemon(d, move |st, cx| st.mutate_hotkeys(|c| c.gamepad_osd_enabled = !gamepad, cx))),
        button_row("hk-reset", "Reset keybindings", hint("Restores all shortcut combinations to their factory defaults."), "Reset Defaults", Variant::Normal, false, on_daemon(d, |st, cx| st.reset_hotkeys(cx))),
    ];

    let binding_rows: Vec<AnyElement> = cfg.bindings.iter().enumerate().map(|(i, b)| {
        let (action, b_on, menu_id): (_, _, SharedString) = (b.action, b.enabled, format!("hk-key-{i}").into());
        let sub = match cfg.find_conflict(action, &b.combo) { Some(o) if b_on => err_hint(format!("Conflicts with {}", o.label())), _ => hint(b.combo.format_label()) };
        let mod_btn = |pfx: &'static str, lbl: &'static str, act: bool, flip: fn(&mut KeyCombo)| {
            button((pfx, i), lbl, if act { Variant::Primary } else { Variant::Normal }, !on, on_daemon(d, move |st, cx| st.mutate_hotkeys(|c| if let Some(x) = c.bindings.iter_mut().find(|x| x.action == action) { flip(&mut x.combo); }, cx)))
        };
        let controls = hbox(6.).flex_wrap().justify_end()
            .child(mod_btn("hk-c", "Ctrl", b.combo.ctrl, |c| c.ctrl = !c.ctrl))
            .child(mod_btn("hk-a", "Alt", b.combo.alt, |c| c.alt = !c.alt))
            .child(mod_btn("hk-s", "Shift", b.combo.shift, |c| c.shift = !c.shift))
            .child(dropdown(&format!("hk-dd-{i}"), &KEY_CHOICES, Some(b.combo.key.as_str()), vr.is_menu_open(menu_id.as_ref()), !on, px(96.), "Key", menu_toggle(view, menu_id), on_daemon_val(d, move |k: String, st, cx| st.mutate_hotkeys(|c| if let Some(x) = c.bindings.iter_mut().find(|x| x.action == action) { x.combo = KeyCombo::new(x.combo.ctrl, x.combo.alt, x.combo.shift, &k); }, cx))))
            .child(switch(("hk-on", i), b_on, !on, on_daemon(d, move |st, cx| st.mutate_hotkeys(|c| if let Some(x) = c.bindings.iter_mut().find(|x| x.action == action) { x.enabled = !b_on; }, cx))));
        row(action.label(), sub, controls).into_any_element()
    }).collect();

    vec![card("HotKeys & EZ OSD", general).into_any_element(), card("Action Bindings", binding_rows).when(!on, |el| el.opacity(0.45)).into_any_element()]
}
