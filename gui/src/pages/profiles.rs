//! Saved profiles (with Undo-able delete & DWC export), Day/Night Schedule, and AppSync rules.

use asusdisplay::appsync::AppRule;
use asusdisplay::profiles::sanitize_profile_name;
use asusdisplay::schedule::ScheduleEntry;
use gpui::{AnyElement, Context, Entity, IntoElement, ParentElement, Styled, Window, div, prelude::FluentBuilder, px};

use crate::state::DaemonState;
use crate::theme::{self, tokens};
use crate::ui::builders::{DEFAULT_DROPDOWN_WIDTH, button_row, dropdown_row, dropdown_row_sized, hbox, hint, switch_row};
use crate::ui::components::{Variant, button, card, dropdown, row, switch};
use crate::ui::shell::{MainView, menu_toggle, on_daemon, on_daemon_val, on_input_key, on_view, on_view_val, prompt_pick, prompt_save};
use crate::worker::{FeatureState, ProfileCmd};

fn save_profile(this: &mut MainView, cx: &mut Context<MainView>) {
    let name = this.profile_name.value.trim().to_string();
    this.daemon.update(cx, |s, cx| if name.is_empty() { s.set_status("Type a name for the profile first", true, cx); } else { s.worker.profile(ProfileCmd::Save { index: s.active, name }); });
    this.profile_name.clear();
}

const HOURS: [(&str, &str); 24] = [
    ("0", "00"), ("1", "01"), ("2", "02"), ("3", "03"), ("4", "04"), ("5", "05"),
    ("6", "06"), ("7", "07"), ("8", "08"), ("9", "09"), ("10", "10"), ("11", "11"),
    ("12", "12"), ("13", "13"), ("14", "14"), ("15", "15"), ("16", "16"), ("17", "17"),
    ("18", "18"), ("19", "19"), ("20", "20"), ("21", "21"), ("22", "22"), ("23", "23"),
];
const MINUTES: [(&str, &str); 12] = [
    ("0", "00"), ("5", "05"), ("10", "10"), ("15", "15"), ("20", "20"), ("25", "25"),
    ("30", "30"), ("35", "35"), ("40", "40"), ("45", "45"), ("50", "50"), ("55", "55"),
];

fn add_schedule_entry(this: &mut MainView, cx: &mut Context<MainView>) {
    let (hour, minute) = (this.schedule_hour.min(23), this.schedule_minute.min(59));
    let target = this.schedule_target.as_deref().and_then(|v| {
        v.strip_prefix("bright:").and_then(|l| l.parse::<u16>().ok()).map(|b| (Some(b), None, format!("Brightness {b}%")))
            .or_else(|| v.strip_prefix("profile:").map(|p| (None, Some(p.to_string()), format!("Profile {p}"))))
    });
    let Some((target_brightness, target_profile, name)) = target else {
        this.daemon.update(cx, |s, cx| s.set_status("Pick a brightness level or saved profile", true, cx)); return;
    };
    this.daemon.update(cx, |s, cx| {
        if let Some(idx) = s.schedule.entries.iter().position(|e| e.hour == hour && e.minute == minute) {
            s.mutate_schedule(|c| {
                let e = &mut c.entries[idx];
                (e.name, e.target_brightness, e.target_profile, e.enabled) = (name, target_brightness, target_profile, true);
            }, cx);
            s.set_status(format!("Updated {:02}:{:02} schedule", hour, minute), false, cx);
        } else {
            let id = s.next_schedule_id(hour, minute);
            s.mutate_schedule(|c| c.entries.push(ScheduleEntry { id, name, hour, minute, target_brightness, target_profile, enabled: true }), cx);
        }
    });
}

fn add_appsync_rule(this: &mut MainView, cx: &mut Context<MainView>) {
    let process = this.rule_process.value.trim().to_string();
    let target = this.rule_mode.as_deref().and_then(|v| {
        v.strip_prefix("profile:").map(|p| (None, Some(p.to_string())))
            .or_else(|| v.strip_prefix("mode:").unwrap_or(v).parse::<u16>().ok().map(|m| (Some(m), None)))
    });
    let (Some((target_mode, target_profile)), false) = (target, process.is_empty()) else {
        this.daemon.update(cx, |s, cx| s.set_status("Type an app name and pick a picture mode or profile", true, cx)); return;
    };
    this.daemon.update(cx, |s, cx| {
        let (id, name) = (s.next_rule_id(), process.trim_end_matches(".exe").to_string());
        s.mutate_appsync(|c| c.rules.push(AppRule { id, name, process_match: process, target_mode, target_profile, monitor: None, enabled: true }), cx);
    });
    this.rule_process.clear();
}

fn dim_if(disabled: bool, el: AnyElement) -> AnyElement { div().when(disabled, |d| d.opacity(0.45)).child(el).into_any_element() }

fn monitor_target_opts(state: &DaemonState, include_active: bool) -> Vec<(String, String)> {
    let mut out: Vec<(String, String)> = Vec::new();
    if include_active { out.push(("active".into(), "Active monitor".into())); }
    out.push(("all".into(), "All monitors".into()));
    for m in &state.monitors {
        if !out.iter().any(|(v, _)| v.eq_ignore_ascii_case(&m.model_name)) { out.push((m.model_name.clone(), m.model_name.clone())); }
    }
    out
}

pub fn render(vr: &MainView, state: &DaemonState, view: &Entity<MainView>, window: &Window) -> Vec<AnyElement> {
    let (d, no_mon, export_dwc) = (&vr.daemon, state.monitors.is_empty(), vr.export_dwc);
    let mut rows = vec![
        hbox(tokens::SPACE_2).px(px(tokens::SPACE_4)).py(px(tokens::SPACE_3))
            .child(vr.profile_name.render("profile-name", window, on_input_key(view, |t, ev, w, cx| if t.profile_name.key(ev, w, cx) { save_profile(t, cx); })))
            .child(button("save-profile", "Save current settings", Variant::Primary, no_mon, on_view(view, save_profile))).into_any_element(),
    ];
    for (i, p) in state.profiles.iter().enumerate() {
        let (apply, export, delete, worker) = (p.name.clone(), p.name.clone(), p.name.clone(), state.worker.clone());
        let actions = hbox(6.)
            .child(button(("apply", i), "Apply", Variant::Primary, no_mon, on_daemon(d, move |s, _| s.worker.profile(ProfileCmd::Apply { index: s.active, name: apply.clone(), auto_keep: false }))))
            .child(button(("export", i), "Export…", Variant::Normal, false, move |_, cx| {
                let (w, name) = (worker.clone(), export.clone());
                prompt_save(cx, &format!("{}.json", sanitize_profile_name(&export)), move |path| w.profile(ProfileCmd::Export { name, path, dwc_format: export_dwc }));
            }))
            .child(button(("delete", i), "Delete", Variant::Danger, false, on_daemon(d, move |s, cx| s.delete_profile(&delete, cx))));
        rows.push(row(p.name.clone(), hint(format!("Saved from {}", p.model)), actions).into_any_element());
    }
    let worker = state.worker.clone();
    rows.push(switch_row("export-dwc-fmt", "Export in DisplayWidget Center format", hint("Exports JSON compatible with official ASUS DisplayWidget Center."), export_dwc, false, on_view(view, |t, _| t.export_dwc = !t.export_dwc)));
    rows.push(button_row("import", "Import a profile", hint("Load an AsusDisplay or official DisplayWidget Center .json export."), "Import…", Variant::Normal, false, move |_, cx| {
        let w = worker.clone(); prompt_pick(cx, false, move |path| w.profile(ProfileCmd::Import { path }));
    }));

    let mut cards = vec![card("Saved Profiles", rows).into_any_element(), card("Day / Night Schedule", schedule_rows(vr, state, view)).into_any_element()];
    let mode = state.feature("mode");
    if mode.is_some() || !state.profiles.is_empty() { cards.push(card("Automatic Picture Mode", appsync_rows(vr, state, mode, view, window)).into_any_element()); }
    cards
}

fn schedule_rows(vr: &MainView, state: &DaemonState, view: &Entity<MainView>) -> Vec<AnyElement> {
    let (d, cfg, on) = (&vr.daemon, &state.schedule, state.schedule.enabled);
    let mut rows = vec![switch_row(
        "schedule-on", "Run brightness & profile schedule",
        hint(state.schedule_active.as_deref().map_or_else(|| "Automatically change brightness or apply a profile at set times of day.".into(), |a| format!("Active: {a}"))),
        on, false, on_daemon(d, move |s, cx| s.mutate_schedule(|c| c.enabled = !on, cx)),
    )];
    if state.monitors.len() > 1 {
        let mon_opts = monitor_target_opts(state, false);
        rows.push(dim_if(!on, dropdown_row("schedule-monitor", "Apply to", None, &mon_opts, Some(cfg.target_monitor.as_deref().unwrap_or("all")), vr.is_menu_open("schedule-monitor"), !on, menu_toggle(view, "schedule-monitor"), on_daemon_val(d, |v: String, s, cx| s.mutate_schedule(|c| c.target_monitor = (v != "all").then_some(v), cx)))));
    }
    if cfg.entries.is_empty() {
        rows.push(dim_if(!on, div().px(px(tokens::SPACE_4)).py(px(tokens::SPACE_3)).text_size(px(tokens::TYPE_META)).text_color(theme::subtle()).child("No times set yet — pick a time below to brighten in the morning or dim at night.").into_any_element()));
    }
    for (i, e) in cfg.entries.iter().enumerate() {
        let target = e.target_profile.as_ref().map(|p| format!("Profile: {p}")).or_else(|| e.target_brightness.map(|b| format!("Brightness {b}%"))).unwrap_or_else(|| e.name.clone());
        let e_on = e.enabled;
        let controls = hbox(10.)
            .child(switch(("sched-on", i), e_on, !on, on_daemon(d, move |s, cx| s.mutate_schedule(|c| if let Some(x) = c.entries.get_mut(i) { x.enabled = !e_on; }, cx))))
            .child(button(("sched-del", i), "Remove", Variant::Danger, !on, on_daemon(d, move |s, cx| s.remove_schedule_entry(i, cx))));
        rows.push(dim_if(!on, row(e.time_label(), hint(target), controls).into_any_element()));
    }
    let mut targets: Vec<(String, String)> = [100u16, 90, 80, 70, 60, 50, 40, 30, 20, 10, 0].into_iter().map(|b| (format!("bright:{b}"), format!("Brightness {b}%"))).collect();
    targets.extend(state.profiles.iter().map(|p| (format!("profile:{}", p.name), format!("Profile: {}", p.name))));
    let (cur_h, cur_m) = (vr.schedule_hour.to_string(), vr.schedule_minute.to_string());
    let lbl = |t: &'static str| div().text_size(px(tokens::TYPE_NUM)).text_color(theme::subtle()).child(t);
    rows.push(dim_if(!on, hbox(tokens::SPACE_2).flex_wrap().px(px(tokens::SPACE_4)).py(px(tokens::SPACE_3))
        .child(lbl("At"))
        .child(dropdown("schedule-hour", &HOURS, Some(cur_h.as_str()), vr.is_menu_open("schedule-hour"), !on, px(76.), "HH", menu_toggle(view, "schedule-hour"), on_view_val(view, |v: String, t, _| if let Ok(h) = v.parse::<u8>() { t.schedule_hour = h.min(23); })))
        .child(lbl(":"))
        .child(dropdown("schedule-min", &MINUTES, Some(cur_m.as_str()), vr.is_menu_open("schedule-min"), !on, px(76.), "MM", menu_toggle(view, "schedule-min"), on_view_val(view, |v: String, t, _| if let Ok(m) = v.parse::<u8>() { t.schedule_minute = m.min(59); })))
        .child(lbl("set"))
        .child(dropdown("schedule-new-target", &targets, vr.schedule_target.as_deref(), vr.is_menu_open("schedule-new-target"), !on, px(DEFAULT_DROPDOWN_WIDTH), "Select target…", menu_toggle(view, "schedule-new-target"), on_view_val(view, |v, t, _| t.schedule_target = Some(v))))
        .child(button("schedule-add", "Add", Variant::Primary, !on, on_view(view, add_schedule_entry))).into_any_element()));
    rows
}

fn appsync_rows(vr: &MainView, state: &DaemonState, mode: Option<&FeatureState>, view: &Entity<MainView>, window: &Window) -> Vec<AnyElement> {
    let (d, cfg, on) = (&vr.daemon, &state.appsync, state.appsync.enabled);
    let modes: Vec<(String, String)> = mode.map_or_else(Vec::new, |m| m.choices.iter().map(|c| (c.raw.to_string(), c.label.to_string())).collect());
    let mut rule_targets: Vec<(String, String)> = modes.iter().map(|(v, l)| (format!("mode:{v}"), l.clone())).collect();
    rule_targets.extend(state.profiles.iter().map(|p| (format!("profile:{}", p.name), format!("Profile: {}", p.name))));
    let mode_lbl = |raw: u16| modes.iter().find(|(v, _)| *v == raw.to_string()).map_or("Unknown mode", |(_, l)| l.as_str()).to_string();

    let mut rows = vec![switch_row(
        "appsync-on", "Switch picture mode for apps",
        hint(state.appsync_match.as_deref().map_or_else(|| "When an app below is running, the monitor switches to its mode or profile.".into(), |r| format!("Now using the mode for {r}"))),
        on, false, on_daemon(d, move |s, cx| s.mutate_appsync(|c| c.enabled = !on, cx)),
    )];
    if state.monitors.len() > 1 {
        let mon_opts = monitor_target_opts(state, true);
        rows.push(dim_if(!on, dropdown_row("appsync-monitor", "Apply to", None, &mon_opts, Some(cfg.target_monitor.as_deref().unwrap_or("active")), vr.is_menu_open("appsync-monitor"), !on, menu_toggle(view, "appsync-monitor"), on_daemon_val(d, |v: String, s, cx| s.mutate_appsync(|c| c.target_monitor = (v != "active").then_some(v), cx)))));
    }
    if !modes.is_empty() {
        let mut fb = vec![("none".to_string(), "Leave it".to_string())]; fb.extend(modes.iter().cloned());
        let cur_fb = cfg.default_mode.map_or_else(|| "none".into(), |m| m.to_string());
        rows.push(dim_if(!on, dropdown_row("appsync-fallback", "When no matching app is open", None, &fb, Some(cur_fb.as_str()), vr.is_menu_open("appsync-fallback"), !on, menu_toggle(view, "appsync-fallback"), on_daemon_val(d, |v: String, s, cx| s.mutate_appsync(|c| c.default_mode = v.parse().ok(), cx)))));
    }
    for (i, r) in cfg.rules.iter().enumerate() {
        let target = r.target_profile.as_deref().map_or_else(|| r.target_mode.map(mode_lbl).unwrap_or_default(), |p| format!("Profile {p}"));
        let mon_tag = r.monitor.as_deref().map_or_else(String::new, |m| format!(" [{m}]"));
        let r_on = r.enabled;
        let controls = hbox(10.)
            .child(switch(("rule-on", i), r_on, !on, on_daemon(d, move |s, cx| s.mutate_appsync(|c| if let Some(x) = c.rules.get_mut(i) { x.enabled = !r_on; }, cx))))
            .child(button(("rule-del", i), "Remove", Variant::Danger, !on, on_daemon(d, move |s, cx| s.remove_appsync_rule(i, cx))));
        rows.push(dim_if(!on, row(r.name.clone(), hint(format!("{}{mon_tag} → {target}", r.process_match)), controls).into_any_element()));
    }
    let only_mon = cfg.only_when_on_monitor;
    rows.push(dim_if(!on, switch_row("appsync-on-mon", "Only trigger on active monitor", hint("Only switch when the app is in the foreground on that monitor."), only_mon, !on, on_daemon(d, move |s, cx| s.mutate_appsync(|c| c.only_when_on_monitor = !only_mon, cx)))));
    if !state.installed_apps.is_empty() {
        let app_opts: Vec<(String, String)> = state.installed_apps.iter().take(80).map(|a| (a.process_match.clone(), format!("{} ({})", a.name, a.process_match))).collect();
        rows.push(dim_if(!on, dropdown_row_sized("appsync-pick-app", "Pick installed app", hint("Select an installed or running app to prefill the rule below."), &app_opts, None, vr.is_menu_open("appsync-pick-app"), !on, px(DEFAULT_DROPDOWN_WIDTH), "Select app…", menu_toggle(view, "appsync-pick-app"), on_view_val(view, |v: String, t, _| t.rule_process.set_value(v)))));
    }
    rows.push(dim_if(!on, hbox(tokens::SPACE_2).px(px(tokens::SPACE_4)).py(px(tokens::SPACE_3))
        .child(vr.rule_process.render("rule-process", window, on_input_key(view, |t, ev, w, cx| if t.rule_process.key(ev, w, cx) { add_appsync_rule(t, cx); })))
        .child(dropdown("appsync-new-mode", &rule_targets, vr.rule_mode.as_deref(), vr.is_menu_open("appsync-new-mode"), !on, px(DEFAULT_DROPDOWN_WIDTH), "Select target…", menu_toggle(view, "appsync-new-mode"), on_view_val(view, |v, t, _| t.rule_mode = Some(v))))
        .child(button("rule-add", "Add", Variant::Primary, !on, on_view(view, add_appsync_rule))).into_any_element()));
    rows
}
