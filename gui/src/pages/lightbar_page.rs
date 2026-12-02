use std::rc::Rc;

use gpui::{AnyElement, Entity, InteractiveElement, IntoElement, ParentElement, SharedString, StatefulInteractiveElement, Styled, Window, div, px, rgb};

use asusdisplay::lightbar::{LightBarAppRule, LightBarAutoMode, LightBarAutoOff, LightBarScheduleSlot};

use crate::app::{DaemonState, MainView, hint, on_daemon};
use crate::components::{Callback, Variant, button, card, dropdown, row, segmented, slider, switch};
use crate::theme;
use crate::worker::{RgbEffect, WorkerCommand};

pub fn render(
    view_ref: &MainView,
    state: &DaemonState,
    view: &Entity<MainView>,
    window: &mut Window,
) -> Vec<AnyElement> {
    let Some(lb) = &state.lightbar else {
        return Vec::new();
    };
    let s = lb.state.clone();
    let d = &view_ref.daemon;

    let mut cards = Vec::new();
    if s.overpower {
        cards.push(
            card(
                "Power Warning",
                vec![row(
                    "USB Over-Power Detected",
                    Some(("Lower front brightness or switch USB port to prevent throttling.".into(), theme::gold())),
                    div().text_size(px(13.)).text_color(theme::love()).child("Throttled"),
                )
                .into_any_element()],
            )
            .into_any_element(),
        );
    }

    // ---- Front White CT (Independent) ----
    let front_on = s.front_on;
    let cur_b = s.brightness;
    let cur_k = s.kelvin;
    let quick_temps: Vec<(String, String)> = [
        ("2700", "2700K"),
        ("3650", "3650K"),
        ("4600", "4600K"),
        ("5550", "5550K"),
        ("6500", "6500K"),
    ]
    .into_iter()
    .map(|(v, l)| (v.to_string(), l.to_string()))
    .collect();
    let matched_k = quick_temps.iter().find(|(v, _)| v == &cur_k.to_string()).map(|(v, _)| v.clone());

    let white_rows = vec![
        row(
            "Front light power",
            hint(format!(
                "{} device(s){}",
                lb.count,
                s.firmware.as_ref().map(|f| format!(" · FW {f}")).unwrap_or_default()
            )),
            switch("lb-front-power", front_on, false, on_daemon(d, move |st, cx| {
                let b = if !front_on && cur_b == 0 { 70 } else { cur_b };
                st.update_lightbar(
                    WorkerCommand::SetLightBarFront { on: !front_on, brightness: b, kelvin: cur_k },
                    |l| {
                        l.front_on = !front_on;
                        l.brightness = b;
                    },
                    cx,
                );
            })),
        )
        .into_any_element(),
        row(
            "Front brightness",
            None,
            slider(
                "lb-level",
                u16::from(cur_b),
                100,
                false,
                Rc::new({
                    let d = d.clone();
                    move |v: u16, _, cx| {
                        let b = v.min(100) as u8;
                        d.update(cx, |st, cx| {
                            st.update_lightbar(
                                WorkerCommand::SetLightBarFront { on: b > 0, brightness: b, kelvin: cur_k },
                                |l| {
                                    l.front_on = b > 0;
                                    l.brightness = b;
                                },
                                cx,
                            );
                        });
                    }
                }),
            ),
        )
        .into_any_element(),
        row(
            format!("Color temperature ({cur_k} K)"),
            None,
            slider(
                "lb-kelvin",
                cur_k.saturating_sub(2700),
                3800,
                false,
                Rc::new({
                    let d = d.clone();
                    move |v: u16, _, cx| {
                        let k = 2700 + v.min(3800);
                        let b = if cur_b == 0 { 70 } else { cur_b };
                        d.update(cx, |st, cx| {
                            st.update_lightbar(
                                WorkerCommand::SetLightBarFront { on: true, brightness: b, kelvin: k },
                                |l| {
                                    l.front_on = true;
                                    l.brightness = b;
                                    l.kelvin = k;
                                },
                                cx,
                            );
                        });
                    }
                }),
            ),
        )
        .into_any_element(),
        row(
            "Quick temperature",
            None,
            segmented(
                "lb-temp-quick",
                &quick_temps,
                matched_k.as_deref(),
                false,
                Rc::new({
                    let d = d.clone();
                    move |v: String, _, cx| {
                        let k = v.parse().unwrap_or(4600);
                        let b = if cur_b == 0 { 70 } else { cur_b };
                        d.update(cx, |st, cx| {
                            st.update_lightbar(
                                WorkerCommand::SetLightBarFront { on: true, brightness: b, kelvin: k },
                                |l| {
                                    l.front_on = true;
                                    l.brightness = b;
                                    l.kelvin = k;
                                },
                                cx,
                            );
                        });
                    }
                }),
            ),
        )
        .into_any_element(),
    ];
    cards.push(card("Front White Light", white_rows).into_any_element());

    // ---- Back Aura RGB (Independent) ----
    const EFFECTS: [(&str, RgbEffect); 5] = [
        ("Static", RgbEffect::Static),
        ("Breathing", RgbEffect::Breath),
        ("Strobe", RgbEffect::Strobe),
        ("Cycle", RgbEffect::Cycle),
        ("Rainbow", RgbEffect::Rainbow),
    ];
    const SWATCHES: [(u8, u8, u8); 7] = [
        (235, 111, 146),
        (246, 193, 119),
        (156, 207, 216),
        (49, 116, 143),
        (196, 167, 231),
        (235, 188, 186),
        (255, 255, 255),
    ];
    let rgb_on = s.rgb_on;
    let (r, g, b) = (s.r, s.g, s.b);
    let effect = s.effect;
    let effects: Vec<(String, String)> = EFFECTS.iter().enumerate().map(|(i, (l, _))| (i.to_string(), l.to_string())).collect();
    let cur_eff_idx = EFFECTS.iter().position(|(_, e)| *e == effect).unwrap_or(0);

    let swatches = div().flex().gap(px(8.)).children(SWATCHES.iter().map(|&(sr, sg, sb)| {
        let active = rgb_on && (r, g, b) == (sr, sg, sb);
        div()
            .id(SharedString::from(format!("swatch-{sr}-{sg}-{sb}")))
            .size(px(24.))
            .rounded_full()
            .bg(rgb(u32::from(sr) << 16 | u32::from(sg) << 8 | u32::from(sb)))
            .border_2()
            .border_color(if active { theme::text() } else { theme::surface() })
            .cursor_pointer()
            .on_click({
                let d = d.clone();
                move |_, _, cx| {
                    d.update(cx, |st, cx| {
                        st.update_lightbar(
                            WorkerCommand::SetLightBarRgb { on: true, effect, r: sr, g: sg, b: sb },
                            |l| {
                                l.rgb_on = true;
                                (l.r, l.g, l.b) = (sr, sg, sb);
                            },
                            cx,
                        );
                    });
                }
            })
    }));

    let rgb_slider = |id: &'static str, label: &'static str, val: u8, make: fn(u8, u8, u8, u8) -> (u8, u8, u8)| {
        let d = d.clone();
        row(
            label,
            None,
            slider(
                id,
                u16::from(val),
                255,
                false,
                Rc::new(move |v: u16, _, cx| {
                    let (nr, ng, nb) = make(v.min(255) as u8, r, g, b);
                    d.update(cx, |st, cx| {
                        st.update_lightbar(
                            WorkerCommand::SetLightBarRgb { on: true, effect, r: nr, g: ng, b: nb },
                            |l| {
                                l.rgb_on = true;
                                (l.r, l.g, l.b) = (nr, ng, nb);
                            },
                            cx,
                        );
                    });
                }),
            ),
        )
        .into_any_element()
    };

    let rgb_rows = vec![
        row(
            "Back Aura RGB power",
            None,
            switch("lb-rgb-power", rgb_on, false, on_daemon(d, move |st, cx| {
                st.update_lightbar(
                    WorkerCommand::SetLightBarRgb { on: !rgb_on, effect, r, g, b },
                    |l| l.rgb_on = !rgb_on,
                    cx,
                );
            })),
        )
        .into_any_element(),
        row(
            "Effect",
            None,
            segmented(
                "lb-effect",
                &effects,
                rgb_on.then(|| cur_eff_idx.to_string()).as_deref(),
                false,
                Rc::new({
                    let d = d.clone();
                    move |v: String, _, cx| {
                        let eff = EFFECTS[v.parse::<usize>().unwrap_or(0).min(4)].1;
                        d.update(cx, |st, cx| {
                            st.update_lightbar(
                                WorkerCommand::SetLightBarRgb { on: true, effect: eff, r, g, b },
                                |l| {
                                    l.rgb_on = true;
                                    l.effect = eff;
                                },
                                cx,
                            );
                        });
                    }
                }),
            ),
        )
        .into_any_element(),
        row("Swatches", None, swatches).into_any_element(),
        rgb_slider("lb-r", "Red", r, |nr, _, og, ob| (nr, og, ob)),
        rgb_slider("lb-g", "Green", g, |ng, or, _, ob| (or, ng, ob)),
        rgb_slider("lb-b", "Blue", b, |nb, or, og, _| (or, og, nb)),
    ];
    cards.push(card("Back Aura RGB Lighting", rgb_rows).into_any_element());

    // ---- 7 Custom Presets ----
    let mut preset_rows = Vec::new();
    for (i, p) in lb.presets.iter().enumerate() {
        let name = p.name.clone();
        let is_active = lb.active_preset.as_deref() == Some(p.name.as_str());
        let summary = format!(
            "{}Front: {} ({}% / {}K) · RGB: {}",
            if is_active { "Active · " } else { "" },
            if p.front_on { "On" } else { "Off" },
            p.brightness,
            p.kelvin,
            if p.rgb_on { "On" } else { "Off" }
        );
        let actions = div()
            .flex()
            .gap(px(6.))
            .child(button(("lb-p-apply", i), if is_active { "Applied" } else { "Apply" }, Variant::Primary, false, {
                let d = d.clone();
                let n = name.clone();
                move |_, cx| d.update(cx, |st, _| st.worker.send(WorkerCommand::ApplyLightBarPreset { name: n.clone() }))
            }))
            .child(button(("lb-p-save", i), "Save Current", Variant::Normal, false, {
                let d = d.clone();
                let n = name.clone();
                move |_, cx| d.update(cx, |st, _| st.worker.send(WorkerCommand::SaveLightBarPreset { name: n.clone() }))
            }))
            .child(button(("lb-p-reset", i), "Reset", Variant::Normal, false, {
                let d = d.clone();
                move |_, cx| d.update(cx, |st, _| st.worker.send(WorkerCommand::ResetLightBarPreset { name: name.clone() }))
            }));
        preset_rows.push(row(p.name.clone(), hint(summary), actions).into_any_element());
    }
    cards.push(card("Presets", preset_rows).into_any_element());

    // ---- Automation Card ----
    let auto = lb.auto_config.clone();
    let mode_opts: Vec<(String, String)> = [
        ("none", "Manual"),
        ("app-sync", "AppSync"),
        ("schedule", "Schedule"),
    ]
    .into_iter()
    .map(|(k, l)| (k.to_string(), l.to_string()))
    .collect();
    let cur_mode = match auto.mode {
        LightBarAutoMode::None => "none",
        LightBarAutoMode::AppSync => "app-sync",
        LightBarAutoMode::Schedule => "schedule",
    };
    let off_opts: Vec<(String, String)> = [
        ("none", "Never"),
        ("follow-screen-off", "Monitor Standby (0xD6)"),
        ("follow-suspend", "System Suspend"),
    ]
    .into_iter()
    .map(|(k, l)| (k.to_string(), l.to_string()))
    .collect();
    let cur_off = match auto.auto_off {
        LightBarAutoOff::None => "none",
        LightBarAutoOff::FollowScreenOff => "follow-screen-off",
        LightBarAutoOff::FollowSuspend => "follow-suspend",
    };

    let auto_clone = auto.clone();
    let auto_clone2 = auto.clone();
    let mut auto_rows = vec![
        row(
            "Lighting automation",
            hint("Automatically switch Light Bar preset by active app or time of day."),
            segmented(
                "lb-auto-mode",
                &mode_opts,
                Some(cur_mode),
                false,
                Rc::new({
                    let d = d.clone();
                    move |v: String, _, cx| {
                        let mut cfg = auto_clone.clone();
                        cfg.mode = match v.as_str() {
                            "app-sync" => LightBarAutoMode::AppSync,
                            "schedule" => LightBarAutoMode::Schedule,
                            _ => LightBarAutoMode::None,
                        };
                        d.update(cx, |st, _| st.worker.send(WorkerCommand::SaveLightBarAutoConfig { config: cfg.clone() }));
                    }
                }),
            ),
        )
        .into_any_element(),
        row(
            "Auto light-off",
            hint("Turns off the light bar when the monitor enters DPMS standby (VCP 0xD6)."),
            segmented(
                "lb-auto-off",
                &off_opts,
                Some(cur_off),
                false,
                Rc::new({
                    let d = d.clone();
                    move |v: String, _, cx| {
                        let mut cfg = auto_clone2.clone();
                        cfg.auto_off = match v.as_str() {
                            "follow-screen-off" => LightBarAutoOff::FollowScreenOff,
                            "follow-suspend" => LightBarAutoOff::FollowSuspend,
                            _ => LightBarAutoOff::None,
                        };
                        d.update(cx, |st, _| st.worker.send(WorkerCommand::SaveLightBarAutoConfig { config: cfg.clone() }));
                    }
                }),
            ),
        )
        .into_any_element(),
    ];

    if auto.mode == LightBarAutoMode::AppSync {
        for (i, r) in auto.app_rules.iter().enumerate() {
            let cfg_del = auto.clone();
            auto_rows.push(
                row(
                    r.process_match.clone(),
                    hint(format!("Preset: {}", r.preset_name)),
                    button(("lb-app-del", i), "Remove", Variant::Danger, false, {
                        let d = d.clone();
                        move |_, cx| {
                            let mut cfg = cfg_del.clone();
                            if i < cfg.app_rules.len() {
                                cfg.app_rules.remove(i);
                            }
                            d.update(cx, |st, _| st.worker.send(WorkerCommand::SaveLightBarAutoConfig { config: cfg.clone() }));
                        }
                    }),
                )
                .into_any_element(),
            );
        }
        let preset_opts: Vec<(String, String)> = lb.presets.iter().map(|p| (p.name.clone(), p.name.clone())).collect();
        let menu_id: SharedString = "lb-app-preset-menu".into();
        let open = view_ref.open_menu.as_ref() == Some(&menu_id);
        let toggle: Callback<bool> = {
            let (view, menu_id) = (view.clone(), menu_id.clone());
            Rc::new(move |o, _, cx| view.update(cx, |this, cx| { this.open_menu = o.then(|| menu_id.clone()); cx.notify(); }))
        };
        let pick: Callback<String> = {
            let view = view.clone();
            Rc::new(move |v, _, cx| view.update(cx, |this, cx| { this.lb_rule_preset = Some(v); cx.notify(); }))
        };
        let selected_preset = view_ref.lb_rule_preset.clone().or_else(|| preset_opts.first().map(|p| p.0.clone()));
        let cfg_add = auto.clone();
        auto_rows.push(
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .px(px(16.))
                .py(px(12.))
                .child(view_ref.lb_rule_process.render("lb-rule-proc", window, {
                    let view = view.clone();
                    move |ev, _, cx| view.update(cx, |this, cx| { this.lb_rule_process.key(ev, cx); cx.notify(); })
                }))
                .child(dropdown("lb-app-preset-menu", &preset_opts, selected_preset.as_deref(), open, false, toggle, pick))
                .child(button("lb-rule-add", "Add App Rule", Variant::Primary, false, {
                    let view = view.clone();
                    let d = d.clone();
                    let sel = selected_preset.unwrap_or_else(|| "Gaming".into());
                    move |_, cx| {
                        let proc_name = view.read(cx).lb_rule_process.value.trim().to_string();
                        if !proc_name.is_empty() {
                            let mut cfg = cfg_add.clone();
                            cfg.app_rules.push(LightBarAppRule { process_match: proc_name, preset_name: sel.clone(), enabled: true });
                            d.update(cx, |st, _| st.worker.send(WorkerCommand::SaveLightBarAutoConfig { config: cfg.clone() }));
                            view.update(cx, |this, _| this.lb_rule_process.value.clear());
                        }
                    }
                }))
                .into_any_element(),
        );
    } else if auto.mode == LightBarAutoMode::Schedule {
        for (i, slot) in auto.schedule_slots.iter().enumerate() {
            let cfg_del = auto.clone();
            auto_rows.push(
                row(
                    format!("{:02}:{:02} – {:02}:{:02}", slot.start_hour, slot.start_min, slot.end_hour, slot.end_min),
                    hint(format!("Preset: {}", slot.preset_name)),
                    button(("lb-slot-del", i), "Remove", Variant::Danger, false, {
                        let d = d.clone();
                        move |_, cx| {
                            let mut cfg = cfg_del.clone();
                            if i < cfg.schedule_slots.len() {
                                cfg.schedule_slots.remove(i);
                            }
                            d.update(cx, |st, _| st.worker.send(WorkerCommand::SaveLightBarAutoConfig { config: cfg.clone() }));
                        }
                    }),
                )
                .into_any_element(),
            );
        }
        let preset_opts: Vec<(String, String)> = lb.presets.iter().map(|p| (p.name.clone(), p.name.clone())).collect();
        let selected_preset = view_ref.lb_rule_preset.clone().or_else(|| preset_opts.first().map(|p| p.0.clone())).unwrap_or_else(|| "Night".into());
        let cfg_add = auto.clone();
        auto_rows.push(
            row(
                "Quick Night Schedule",
                hint("Adds 22:00 – 06:00 slot with selected preset (edits via lightbar_auto.json also supported)."),
                button("lb-add-night-slot", format!("Add 22:00–06:00 ({selected_preset})"), Variant::Primary, false, {
                    let d = d.clone();
                    move |_, cx| {
                        let mut cfg = cfg_add.clone();
                        if cfg.schedule_slots.len() < 10 {
                            cfg.schedule_slots.push(LightBarScheduleSlot {
                                start_hour: 22,
                                start_min: 0,
                                end_hour: 6,
                                end_min: 0,
                                preset_name: selected_preset.clone(),
                                enabled: true,
                            });
                            d.update(cx, |st, _| st.worker.send(WorkerCommand::SaveLightBarAutoConfig { config: cfg.clone() }));
                        }
                    }
                }),
            )
            .into_any_element(),
        );
    }

    cards.push(card("Light Bar Automation", auto_rows).into_any_element());
    cards
}
