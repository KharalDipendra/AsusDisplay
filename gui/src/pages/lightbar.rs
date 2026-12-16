//! ROG Aura Monitor Light Bar (ALB01) control page with Kelvin slider readout and zero per-frame config clones.

use asusdisplay::lightbar::{LightBarAppRule, LightBarAutoMode, LightBarAutoOff, LightBarScheduleSlot};
use gpui::{AnyElement, Entity, InteractiveElement, IntoElement, ParentElement, SharedString, StatefulInteractiveElement, Styled, Window, div, px, rgb};

use crate::state::DaemonState;
use crate::theme::{self, tokens};
use crate::ui::builders::{DEFAULT_DROPDOWN_WIDTH, badge, button_row, hbox, hint, opts, segmented_row, slider_row, switch_row, warn_hint};
use crate::ui::components::{Variant, button, card, dropdown, row};
use crate::ui::shell::{MainView, menu_toggle, on_daemon, on_daemon_val, on_input_key, on_view_val};
use crate::worker::{LightBarCmd, RgbEffect};

const EFFECTS: [(&str, RgbEffect); 5] = [
    ("Static", RgbEffect::Static), ("Breathing", RgbEffect::Breath), ("Strobe", RgbEffect::Strobe),
    ("Cycle", RgbEffect::Cycle), ("Rainbow", RgbEffect::Rainbow),
];
const SWATCHES: [(u8, u8, u8); 7] = [
    (235, 111, 146), (246, 193, 119), (156, 207, 216), (49, 116, 143),
    (196, 167, 231), (235, 188, 186), (255, 255, 255),
];

pub fn render(vr: &MainView, state: &DaemonState, view: &Entity<MainView>, window: &mut Window) -> Vec<AnyElement> {
    let Some(lb) = &state.lightbar else { return Vec::new() };
    let (s, d) = (&lb.state, &vr.daemon);
    let mut cards = Vec::new();
    if s.overpower {
        cards.push(card("Power Warning", vec![row("USB Over-Power Detected", warn_hint("Lower front brightness or switch USB port to prevent throttling."), badge("Throttled", theme::love())).into_any_element()]).into_any_element());
    }

    let (front_on, cur_b, cur_k) = (s.front_on, s.brightness, s.kelvin);
    let quick_temps = opts(&[("2700", "2700K"), ("3650", "3650K"), ("4600", "4600K"), ("5550", "5550K"), ("6500", "6500K")]);
    let cur_k_str = cur_k.to_string();
    let matched_k = quick_temps.iter().find(|(v, _)| *v == cur_k_str).map(|(v, _)| v.as_str());
    cards.push(card("Front White Light", vec![
        switch_row("lb-front-power", "Front light power", hint(format!("{} device(s){}", lb.count, s.firmware.as_ref().map(|f| format!(" · FW {f}")).unwrap_or_default())), front_on, false, on_daemon(d, move |st, cx| {
            let b = if !front_on && cur_b == 0 { 70 } else { cur_b };
            st.update_lightbar(LightBarCmd::SetFront { on: !front_on, brightness: b, kelvin: cur_k }, |l| { l.front_on = !front_on; l.brightness = b; }, cx);
        })),
        slider_row("lb-level", "Front brightness", None, u16::from(cur_b), 100, Some(format!("{cur_b}%")), false, on_daemon_val(d, move |v: u16, st, cx| {
            let b = v.min(100) as u8;
            st.update_lightbar(LightBarCmd::SetFront { on: b > 0, brightness: b, kelvin: cur_k }, |l| { l.front_on = b > 0; l.brightness = b; }, cx);
        })),
        slider_row("lb-kelvin", "Color temperature", None, cur_k.saturating_sub(2700), 3800, Some(format!("{cur_k} K")), false, on_daemon_val(d, move |v: u16, st, cx| {
            let (k, b) = (2700 + v.min(3800), if cur_b == 0 { 70 } else { cur_b });
            st.update_lightbar(LightBarCmd::SetFront { on: true, brightness: b, kelvin: k }, |l| { l.front_on = true; l.brightness = b; l.kelvin = k; }, cx);
        })),
        segmented_row("lb-temp-quick", "Quick temperature", None, &quick_temps, matched_k, false, on_daemon_val(d, move |v: String, st, cx| {
            let (k, b) = (v.parse().unwrap_or(4600), if cur_b == 0 { 70 } else { cur_b });
            st.update_lightbar(LightBarCmd::SetFront { on: true, brightness: b, kelvin: k }, |l| { l.front_on = true; l.brightness = b; l.kelvin = k; }, cx);
        })),
    ]).into_any_element());

    let (rgb_on, r, g, b, effect) = (s.rgb_on, s.r, s.g, s.b, s.effect);
    let effect_opts: Vec<(String, &str)> = EFFECTS.iter().enumerate().map(|(i, (l, _))| (i.to_string(), *l)).collect();
    let cur_eff = EFFECTS.iter().position(|(_, e)| *e == effect).unwrap_or(0).to_string();
    let swatches = hbox(tokens::SPACE_2).children(SWATCHES.iter().map(|&(sr, sg, sb)| {
        let (active, d2) = (rgb_on && (r, g, b) == (sr, sg, sb), d.clone());
        div().id(SharedString::from(format!("swatch-{sr}-{sg}-{sb}"))).size(px(24.)).rounded_full()
            .bg(rgb(u32::from(sr) << 16 | u32::from(sg) << 8 | u32::from(sb))).border_2()
            .border_color(if active { theme::text() } else { theme::surface() }).cursor_pointer()
            .on_click(move |_, _, cx| d2.update(cx, |st, cx| st.update_lightbar(LightBarCmd::SetRgb { on: true, effect, r: sr, g: sg, b: sb }, |l| { l.rgb_on = true; (l.r, l.g, l.b) = (sr, sg, sb); }, cx)))
    }));
    let rgb_slider = |id: &'static str, lbl: &'static str, val: u8, make: fn(u8, u8, u8, u8) -> (u8, u8, u8)| {
        slider_row(id, lbl, None, u16::from(val), 255, None, false, on_daemon_val(d, move |v: u16, st, cx| {
            let (nr, ng, nb) = make(v.min(255) as u8, r, g, b);
            st.update_lightbar(LightBarCmd::SetRgb { on: true, effect, r: nr, g: ng, b: nb }, |l| { l.rgb_on = true; (l.r, l.g, l.b) = (nr, ng, nb); }, cx);
        }))
    };
    cards.push(card("Back Aura RGB Lighting", vec![
        switch_row("lb-rgb-power", "Back Aura RGB power", None, rgb_on, false, on_daemon(d, move |st, cx| st.update_lightbar(LightBarCmd::SetRgb { on: !rgb_on, effect, r, g, b }, |l| l.rgb_on = !rgb_on, cx))),
        segmented_row("lb-effect", "Effect", None, &effect_opts, rgb_on.then_some(cur_eff.as_str()), false, on_daemon_val(d, move |v: String, st, cx| {
            let eff = EFFECTS[v.parse::<usize>().unwrap_or(0).min(4)].1;
            st.update_lightbar(LightBarCmd::SetRgb { on: true, effect: eff, r, g, b }, |l| { l.rgb_on = true; l.effect = eff; }, cx);
        })),
        row("Swatches", None, swatches).into_any_element(),
        rgb_slider("lb-r", "Red", r, |nr, _, og, ob| (nr, og, ob)),
        rgb_slider("lb-g", "Green", g, |ng, or, _, ob| (or, ng, ob)),
        rgb_slider("lb-b", "Blue", b, |nb, or, og, _| (or, og, nb)),
    ]).into_any_element());

    let preset_rows: Vec<AnyElement> = lb.presets.iter().enumerate().map(|(i, p)| {
        let (n1, n2, n3, act) = (p.name.clone(), p.name.clone(), p.name.clone(), lb.active_preset.as_deref() == Some(p.name.as_str()));
        let sum = format!("{}Front: {} ({}% / {}K) · RGB: {}", if act { "Active · " } else { "" }, if p.front_on { "On" } else { "Off" }, p.brightness, p.kelvin, if p.rgb_on { "On" } else { "Off" });
        row(p.name.clone(), hint(sum), hbox(6.)
            .child(button(("lb-p-apply", i), if act { "Applied" } else { "Apply" }, Variant::Primary, false, on_daemon(d, move |st, _| st.worker.lightbar(LightBarCmd::ApplyPreset { name: n1.clone() }))))
            .child(button(("lb-p-save", i), "Save Current", Variant::Normal, false, on_daemon(d, move |st, _| st.worker.lightbar(LightBarCmd::SavePreset { name: n2.clone() }))))
            .child(button(("lb-p-reset", i), "Reset", Variant::Normal, false, on_daemon(d, move |st, _| st.worker.lightbar(LightBarCmd::ResetPreset { name: n3.clone() }))))).into_any_element()
    }).collect();
    cards.push(card("Presets", preset_rows).into_any_element());

    let auto = &lb.auto_config;
    let (mode_opts, off_opts) = (opts(&[("none", "Manual"), ("app-sync", "AppSync"), ("schedule", "Schedule")]), opts(&[("none", "Never"), ("follow-screen-off", "Monitor Standby")]));
    let cur_mode = match auto.mode { LightBarAutoMode::None => "none", LightBarAutoMode::AppSync => "app-sync", LightBarAutoMode::Schedule => "schedule" };
    let cur_off = match auto.auto_off { LightBarAutoOff::FollowScreenOff => "follow-screen-off", _ => "none" };
    let mut auto_rows = vec![
        segmented_row("lb-auto-mode", "Lighting automation", hint("Automatically switch Light Bar preset by active app or time of day."), &mode_opts, Some(cur_mode), false, on_daemon_val(d, |v: String, st, cx| {
            let mode = match v.as_str() { "app-sync" => LightBarAutoMode::AppSync, "schedule" => LightBarAutoMode::Schedule, _ => LightBarAutoMode::None };
            st.mutate_lightbar_auto(|c| c.mode = mode, cx);
        })),
        segmented_row("lb-auto-off", "Auto light-off", hint("Turns off the light bar when the monitor enters standby."), &off_opts, Some(cur_off), false, on_daemon_val(d, |v: String, st, cx| {
            let off = if v == "follow-screen-off" { LightBarAutoOff::FollowScreenOff } else { LightBarAutoOff::None };
            st.mutate_lightbar_auto(|c| c.auto_off = off, cx);
        })),
    ];

    let preset_opts: Vec<(&str, &str)> = lb.presets.iter().map(|p| (p.name.as_str(), p.name.as_str())).collect();
    let sel_preset = vr.lb_rule_preset.as_deref().or_else(|| preset_opts.first().map(|p| p.0));
    if auto.mode == LightBarAutoMode::AppSync {
        for (i, r) in auto.app_rules.iter().enumerate() {
            auto_rows.push(button_row(("lb-app-del", i), r.process_match.clone(), hint(format!("Preset: {}", r.preset_name)), "Remove", Variant::Danger, false, on_daemon(d, move |st, cx| st.mutate_lightbar_auto(|c| if i < c.app_rules.len() { c.app_rules.remove(i); }, cx))));
        }
        let (sel_owned, v_add, d_add) = (sel_preset.unwrap_or("Gaming").to_string(), view.clone(), d.clone());
        auto_rows.push(hbox(tokens::SPACE_2).px(px(tokens::SPACE_4)).py(px(tokens::SPACE_3))
            .child(vr.lb_rule_process.render("lb-rule-proc", window, on_input_key(view, |t, ev, w, cx| { t.lb_rule_process.key(ev, w, cx); })))
            .child(dropdown("lb-app-preset-menu", &preset_opts, sel_preset, vr.is_menu_open("lb-app-preset-menu"), false, px(DEFAULT_DROPDOWN_WIDTH), "Select preset…", menu_toggle(view, "lb-app-preset-menu"), on_view_val(view, |v, t, _| t.lb_rule_preset = Some(v))))
            .child(button("lb-rule-add", "Add App Rule", Variant::Primary, false, move |_, cx| {
                let proc_name = v_add.read(cx).lb_rule_process.value.trim().to_string();
                if !proc_name.is_empty() {
                    let preset_name = sel_owned.clone();
                    d_add.update(cx, |st, cx| st.mutate_lightbar_auto(|c| c.app_rules.push(LightBarAppRule { process_match: proc_name, preset_name, enabled: true }), cx));
                    v_add.update(cx, |t, _| t.lb_rule_process.clear());
                }
            })).into_any_element());
    } else if auto.mode == LightBarAutoMode::Schedule {
        for (i, sl) in auto.schedule_slots.iter().enumerate() {
            auto_rows.push(button_row(("lb-slot-del", i), format!("{:02}:{:02} – {:02}:{:02}", sl.start_hour, sl.start_min, sl.end_hour, sl.end_min), hint(format!("Preset: {}", sl.preset_name)), "Remove", Variant::Danger, false, on_daemon(d, move |st, cx| st.mutate_lightbar_auto(|c| if i < c.schedule_slots.len() { c.schedule_slots.remove(i); }, cx))));
        }
        let sel_owned = sel_preset.unwrap_or("Night").to_string();
        auto_rows.push(button_row("lb-add-night-slot", "Quick Night Schedule", hint("Adds a 22:00 – 06:00 slot using the selected preset."), format!("Add 22:00–06:00 ({sel_owned})"), Variant::Primary, false, on_daemon(d, move |st, cx| {
            let preset_name = sel_owned.clone();
            st.mutate_lightbar_auto(|c| if c.schedule_slots.len() < 10 { c.schedule_slots.push(LightBarScheduleSlot { start_hour: 22, start_min: 0, end_hour: 6, end_min: 0, preset_name, enabled: true }); }, cx);
        })));
    }
    cards.push(card("Light Bar Automation", auto_rows).into_any_element());
    cards
}
