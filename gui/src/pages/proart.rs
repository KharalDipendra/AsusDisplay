//! ProArt Factory Color Report, ICC Profile installer, and CaliContrO MCA02 Dial page.

use asusdisplay::dial::DialMode;
use gpui::{AnyElement, IntoElement, ParentElement};

use crate::state::DaemonState;
use crate::theme;
use crate::ui::builders::{button_row, hbox, hint, segmented_row, switch_row, value_row};
use crate::ui::components::{Variant, button, card, row};
use crate::ui::shell::{MainView, on_daemon, on_daemon_val, prompt_pick, prompt_save};
use crate::worker::ProArtCmd;

pub fn render(vr: &MainView, state: &DaemonState) -> Vec<AnyElement> {
    let (d, active) = (&vr.daemon, state.active);
    let mut report_rows = vec![button_row(
        "cr-fetch", "Factory Calibration Report", hint("Fetches factory delta-E, gamut coverage & gamma measurements by monitor serial number."),
        "Fetch Report", Variant::Primary, state.monitors.get(active).and_then(|m| m.serial.as_ref()).is_none(),
        on_daemon(d, move |st, _| st.worker.proart(ProArtCmd::FetchColorReport { index: active })),
    )];
    if let Some(rep) = state.color_reports.get(&active) {
        let (rep_save, worker) = (rep.clone(), state.worker.clone());
        report_rows.push(button_row("cr-export", format!("{} ({})", rep.model, rep.serial), hint(format!("Date: {} · Meter: {}", rep.date, rep.color_meter)), "Save HTML Report…", Variant::Normal, false, move |_, cx| {
            let (w, r) = (worker.clone(), rep_save.clone());
            prompt_save(cx, &format!("{}_{}_report.html", rep_save.model, rep_save.serial), move |path| w.proart(ProArtCmd::SaveColorReportHtml { report: r, path }));
        }));
        report_rows.push(value_row("sRGB Gamut Coverage", hint(if rep.gamut_pass { "Passed (>99%)" } else { "Below 99%" }), format!("{:.2}%", rep.srgb_coverage_pct), theme::foam()));
        report_rows.push(value_row("Delta-E Color Accuracy", hint(format!("{} patches measured", rep.delta_e_values.len())), format!("Avg {:.2} / Max {:.2}", rep.delta_e_avg, rep.delta_e_max), theme::text()));
        report_rows.push(value_row("White Point & Gamma", hint(format!("CCT pass: {} · Gamma pass: {}", rep.cct_pass, rep.gamma_pass)), format!("{} K · Gamma {:.2}", rep.srgb_cct, rep.srgb_gamma), theme::text()));
    }

    let worker_icc = state.worker.clone();
    let icc_names: Vec<&str> = state.icc_profiles.iter().filter_map(|p| p.file_name().and_then(|s| s.to_str())).filter(|n| n.to_ascii_uppercase().contains("ASUS")).take(8).collect();
    let icc_summary = if icc_names.is_empty() { format!("{} system ICC/ICM profiles installed", state.icc_profiles.len()) } else { format!("ASUS profiles: {}", icc_names.join(", ")) };
    let icc_rows = vec![
        row("Install Color Profile (.icc / .icm)", hint(icc_summary), hbox(6.)
            .child(button("icc-refresh", "Refresh", Variant::Normal, false, on_daemon(d, |st, _| st.worker.proart(ProArtCmd::RefreshIccProfiles))))
            .child(button("icc-install", "Install Profile…", Variant::Normal, false, move |_, cx| { let w = worker_icc.clone(); prompt_pick(cx, false, move |path| w.proart(ProArtCmd::InstallIccProfile { path })); }))).into_any_element(),
        button_row("proart-cal", "Hardware Calibration Tool", hint(if cfg!(windows) { "Launches installed ASUS ProArt Calibration or ProArtCaliContrO utility." } else { "External ASUS calibration binary is Windows-only; use DisplayCAL on Linux." }), "Launch Calibration", Variant::Normal, !cfg!(windows), on_daemon(d, move |st, _| st.worker.proart(ProArtCmd::LaunchCalibration { index: active }))),
    ];

    let mut dial_rows = vec![button_row(
        "dial-refresh", "CaliContrO MCA02 Dial",
        hint(state.dial.as_ref().map_or_else(|| "Not detected (connect via USB to configure).".into(), |i| format!("Connected · FW {} · UUID {}", i.firmware.as_deref().unwrap_or("?"), i.uuid.as_deref().unwrap_or("?")))),
        "Refresh", Variant::Normal, false, on_daemon(d, |st, _| st.worker.proart(ProArtCmd::RefreshDial)),
    )];
    if let Some(info) = &state.dial {
        let mode_opts: Vec<(String, &str)> = [DialMode::CaliContrO, DialMode::AsusRadial, DialMode::MicrosoftRadial, DialMode::Calibration].into_iter().map(|m| ((m as u8).to_string(), m.label())).collect();
        let (cur_mode, vib) = ((info.mode as u8).to_string(), info.vibration);
        dial_rows.push(segmented_row("dial-mode", "Dial Operating Mode", hint("Monitor OSD mode routes the dial wheel and 5-way stick directly to the monitor menu."), &mode_opts, Some(cur_mode.as_str()), false, on_daemon_val(d, |v: String, st, _| if let Some(mode) = v.parse::<u8>().ok().and_then(DialMode::from_raw) { st.worker.proart(ProArtCmd::SetDialMode { mode }); })));
        dial_rows.push(switch_row("dial-vib", "Haptic Vibration", None, vib, false, on_daemon(d, move |st, _| st.worker.proart(ProArtCmd::SetDialVibration { on: !vib }))));
    }

    vec![card("Factory Color Report", report_rows).into_any_element(), card("ICC Profiles & Calibration", icc_rows).into_any_element(), card("ProArt CaliContrO MCA02", dial_rows).into_any_element()]
}
