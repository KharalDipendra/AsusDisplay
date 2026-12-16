//! ZenScreen portable monitor battery & USB-C Power Delivery automation page.

use gpui::{AnyElement, IntoElement};

use crate::state::DaemonState;
use crate::theme;
use crate::ui::builders::{hint, opts, segmented_row, slider_row, switch_row, value_row};
use crate::ui::components::card;
use crate::ui::shell::{MainView, on_daemon, on_daemon_val};

pub fn render(vr: &MainView, state: &DaemonState) -> Vec<AnyElement> {
    let (d, cfg) = (&vr.daemon, &state.zenscreen);
    let (batt, pd_in, pd_out) = (state.feature("battery").map_or_else(|| "–".into(), |f| f.text.clone()), state.feature("pd-in"), state.feature("pd-out"));
    let pd_in_row = match pd_in {
        Some(f) if !f.is_locked() && f.max > 0 => slider_row("zs-pdin", "USB-C Power Delivery Input", hint("Live negotiated charging wattage (0 = paused)."), f.current, f.max, f.is_scaled_readout().then(|| f.text.clone()), false, on_daemon_val(d, |v: u16, st, cx| st.write("pd-in", v.to_string(), false, cx))),
        _ => value_row("USB-C Power Delivery Input", hint("Live negotiated charging wattage (0 = paused)."), pd_in.map_or_else(|| "–".into(), |f| f.text.clone()), theme::subtle()),
    };
    let status_rows = vec![
        value_row("Monitor Battery Level", hint("Reported directly by ZenScreen."), batt, theme::foam()),
        pd_in_row,
        value_row("USB-C Power Delivery Output", None, pd_out.map_or_else(|| "–".into(), |f| f.text.clone()), theme::subtle()),
    ];

    let thresh = opts(&[("10", "10%"), ("20", "20%"), ("30", "30%"), ("40", "40%"), ("60", "60%")]);
    let (bm, oc, bal, spd) = (cfg.battery_mode, cfg.optimized_charging, cfg.balanced_laptop_battery, cfg.stop_pd_out);
    let (bt, pt) = (cfg.battery_threshold.to_string(), cfg.stop_pd_out_threshold.to_string());
    let auto_rows = vec![
        switch_row("zs-batt-mode", "Battery Saving Mode", hint("Caps monitor brightness at 50% while discharging below the threshold."), bm, false, on_daemon(d, move |st, cx| st.mutate_zenscreen(|c| c.battery_mode = !bm, cx))),
        segmented_row("zs-batt-thresh", "Battery Saving Threshold", None, &thresh, Some(bt.as_str()), !bm, on_daemon_val(d, |v: String, st, cx| if let Ok(t) = v.parse::<u8>() { st.mutate_zenscreen(|c| c.battery_threshold = t, cx); })),
        switch_row("zs-opt-charge", "Optimized Battery Charging", hint("Automatically pauses USB-PD charging at >= 81% and resumes at <= 70%."), oc, false, on_daemon(d, move |st, cx| st.mutate_zenscreen(|c| c.optimized_charging = !oc, cx))),
        switch_row("zs-balanced", "Balanced Laptop Battery", hint("Scales monitor USB-PD power draw automatically based on host laptop battery state."), bal, false, on_daemon(d, move |st, cx| st.mutate_zenscreen(|c| c.balanced_laptop_battery = !bal, cx))),
        switch_row("zs-stop-pd", "Stop Power Delivery Output", hint("Turns off reverse USB-PD charging when monitor battery drops below the threshold."), spd, false, on_daemon(d, move |st, cx| st.mutate_zenscreen(|c| c.stop_pd_out = !spd, cx))),
        segmented_row("zs-pd-thresh", "Stop PD-Out Threshold", None, &thresh, Some(pt.as_str()), !spd, on_daemon_val(d, |v: String, st, cx| if let Ok(t) = v.parse::<u8>() { st.mutate_zenscreen(|c| c.stop_pd_out_threshold = t, cx); })),
    ];

    vec![card("ZenScreen Power Status", status_rows).into_any_element(), card("Portable Power Automation", auto_rows).into_any_element()]
}
