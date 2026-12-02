use std::rc::Rc;

use gpui::{AnyElement, IntoElement, ParentElement, Styled, div, px};

use crate::app::{DaemonState, MainView, hint, on_daemon};
use crate::components::{Variant, card, row, segmented, slider, switch};
use crate::theme;
use crate::worker::WorkerCommand;

pub fn render(view_ref: &MainView, state: &DaemonState) -> Vec<AnyElement> {
    let d = &view_ref.daemon;
    let cfg = state.zenscreen.clone();

    let batt = state.feature("battery").map(|f| f.text.clone()).unwrap_or_else(|| "–".into());
    let pd_in = state.feature("pd-in");
    let pd_out = state.feature("pd-out");

    let status_rows = vec![
        row(
            "Monitor Battery Level",
            hint("Reported by ZenScreen over VCP 0xD5."),
            div().text_size(px(14.)).text_color(theme::foam()).child(batt),
        )
        .into_any_element(),
        row(
            "USB-C Power Delivery Input (0xD8)",
            hint("Live negotiated charging wattage (0 = stopped)."),
            match pd_in {
                Some(f) if f.blocked.is_none() && f.max > 0 => {
                    let active = state.active;
                    let d2 = d.clone();
                    slider("zs-pdin", f.current, f.max, false, Rc::new(move |v: u16, _, cx| {
                        d2.update(cx, |st, _| st.worker.send(WorkerCommand::Write { index: active, key: "pd-in", input: v.to_string(), force: false }));
                    }))
                    .into_any_element()
                }
                _ => div().text_size(px(13.)).text_color(theme::subtle()).child(pd_in.map_or_else(|| "–".into(), |f| f.text.clone())).into_any_element(),
            },
        )
        .into_any_element(),
        row(
            "USB-C Power Delivery Output (0xD9)",
            None,
            div().text_size(px(13.)).text_color(theme::subtle()).child(pd_out.map_or_else(|| "–".into(), |f| f.text.clone())),
        )
        .into_any_element(),
    ];

    let thresh_opts: Vec<(String, String)> = [10u8, 20, 30, 40, 60]
        .into_iter()
        .map(|n| (n.to_string(), format!("{n}%")))
        .collect();

    let c1 = cfg.clone();
    let c2 = cfg.clone();
    let c3 = cfg.clone();
    let c4 = cfg.clone();
    let c5 = cfg.clone();
    let c6 = cfg.clone();
    let c7 = cfg.clone();
    let c8 = cfg.clone();

    let auto_rows = vec![
        row(
            "Battery Saving Mode",
            hint("Caps monitor brightness at 50% while discharging below threshold."),
            switch("zs-batt-mode", cfg.battery_mode, false, on_daemon(d, move |st, cx| {
                let mut next = c1.clone();
                next.battery_mode = !next.battery_mode;
                st.update_zenscreen(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "Battery Saving Threshold",
            None,
            segmented("zs-batt-thresh", &thresh_opts, Some(cfg.battery_threshold.to_string().as_str()), !cfg.battery_mode, Rc::new({
                let d = d.clone();
                move |v: String, _, cx| {
                    if let Ok(t) = v.parse::<u8>() {
                        let mut next = c2.clone();
                        next.battery_threshold = t;
                        d.update(cx, |st, cx| st.update_zenscreen(next.clone(), cx));
                    }
                }
            })),
        )
        .into_any_element(),
        row(
            "Optimized Battery Charging",
            hint("Automatically pauses USB-PD charging at >= 81% and resumes at <= 70%."),
            switch("zs-opt-charge", cfg.optimized_charging, false, on_daemon(d, move |st, cx| {
                let mut next = c3.clone();
                next.optimized_charging = !next.optimized_charging;
                st.update_zenscreen(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "Balanced Laptop Battery",
            hint("Scales monitor USB-PD power draw automatically based on host laptop battery state."),
            switch("zs-balanced", cfg.balanced_laptop_battery, false, on_daemon(d, move |st, cx| {
                let mut next = c4.clone();
                next.balanced_laptop_battery = !next.balanced_laptop_battery;
                st.update_zenscreen(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "Stop Power Delivery Output",
            hint("Turns off reverse USB-PD charging (0xD9 = 0) when monitor battery drops below threshold."),
            switch("zs-stop-pd", cfg.stop_pd_out, false, on_daemon(d, move |st, cx| {
                let mut next = c5.clone();
                next.stop_pd_out = !next.stop_pd_out;
                st.update_zenscreen(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "Stop PD-Out Threshold",
            None,
            segmented("zs-pd-thresh", &thresh_opts, Some(cfg.stop_pd_out_threshold.to_string().as_str()), !cfg.stop_pd_out, Rc::new({
                let d = d.clone();
                move |v: String, _, cx| {
                    if let Ok(t) = v.parse::<u8>() {
                        let mut next = c6.clone();
                        next.stop_pd_out_threshold = t;
                        d.update(cx, |st, cx| st.update_zenscreen(next.clone(), cx));
                    }
                }
            })),
        )
        .into_any_element(),
        row(
            "Auto-Dimming When Away",
            hint("Dims ZenScreen when idle; integrates with global OLED/Idle dimming settings."),
            switch("zs-auto-dim", cfg.auto_dim, false, on_daemon(d, move |st, cx| {
                let mut next = c7.clone();
                next.auto_dim = !next.auto_dim;
                st.update_zenscreen(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "Reduce Refresh Rate on Battery",
            hint("Uses 60 Hz refresh rate while running on battery."),
            switch("zs-60hz", cfg.reduce_refresh_on_battery, false, on_daemon(d, move |st, cx| {
                let mut next = c8.clone();
                next.reduce_refresh_on_battery = !next.reduce_refresh_on_battery;
                st.update_zenscreen(next, cx);
            })),
        )
        .into_any_element(),
    ];

    let _ = Variant::Normal;
    vec![
        card("ZenScreen Power Status", status_rows).into_any_element(),
        card("Portable Power Automation", auto_rows).into_any_element(),
    ]
}
