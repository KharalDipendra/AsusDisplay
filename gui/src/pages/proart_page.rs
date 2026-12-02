use std::rc::Rc;

use gpui::{AnyElement, IntoElement, ParentElement, PathPromptOptions, Styled, div, px};

use asusdisplay::dial::DialMode;

use crate::app::{DaemonState, MainView, hint, on_daemon};
use crate::components::{Callback, Variant, button, card, row, segmented, switch};
use crate::theme;
use crate::worker::WorkerCommand;

pub fn render(view_ref: &MainView, state: &DaemonState) -> Vec<AnyElement> {
    let d = &view_ref.daemon;
    let active = state.active;
    let mut cards = Vec::new();

    // ---- Factory Color Calibration Report ----
    let mut report_rows = vec![
        row(
            "Factory Calibration Report",
            hint("Fetches factory delta-E, gamut coverage & gamma measurements by monitor serial number."),
            button(
                "cr-fetch",
                "Fetch Report",
                Variant::Primary,
                state.monitors.get(active).and_then(|m| m.serial.as_ref()).is_none(),
                on_daemon(d, move |st, _| st.worker.send(WorkerCommand::FetchColorReport { index: active })),
            ),
        )
        .into_any_element(),
    ];

    if let Some(rep) = state.color_reports.get(&active) {
        let rep_save = rep.clone();
        let worker = state.worker.clone();
        report_rows.push(
            row(
                format!("{} ({})", rep.model, rep.serial),
                hint(format!("Date: {} · Meter: {}", rep.date, rep.color_meter)),
                button("cr-export", "Save HTML Report…", Variant::Normal, false, move |_, cx| {
                    let filename = format!("{}_{}_report.html", rep_save.model, rep_save.serial);
                    let dir = std::env::home_dir().unwrap_or_default();
                    let rx = cx.prompt_for_new_path(&dir, Some(&filename));
                    let worker = worker.clone();
                    let r = rep_save.clone();
                    cx.spawn(async move |_| {
                        if let Ok(Ok(Some(path))) = rx.await {
                            worker.send(WorkerCommand::SaveColorReportHtml { report: r, path });
                        }
                    })
                    .detach();
                }),
            )
            .into_any_element(),
        );
        report_rows.push(
            row(
                "sRGB Gamut Coverage",
                hint(if rep.gamut_pass { "Passed (>99%)" } else { "Below 99%" }),
                div().text_size(px(14.)).text_color(theme::foam()).child(format!("{:.2}%", rep.srgb_coverage_pct)),
            )
            .into_any_element(),
        );
        report_rows.push(
            row(
                "Delta-E Color Accuracy",
                hint(format!("{} patches measured", rep.delta_e_values.len())),
                div().text_size(px(14.)).text_color(theme::text()).child(format!("Avg {:.2} / Max {:.2}", rep.delta_e_avg, rep.delta_e_max)),
            )
            .into_any_element(),
        );
        report_rows.push(
            row(
                "White Point & Gamma",
                hint(format!("CCT pass: {} · Gamma pass: {}", rep.cct_pass, rep.gamma_pass)),
                div().text_size(px(14.)).text_color(theme::text()).child(format!("{} K · Gamma {:.2}", rep.srgb_cct, rep.srgb_gamma)),
            )
            .into_any_element(),
        );
    }
    cards.push(card("Factory Color Report", report_rows).into_any_element());

    // ---- ICC Profiles & Calibration Tool ----
    let worker_icc = state.worker.clone();
    let icc_names: Vec<String> = state
        .icc_profiles
        .iter()
        .filter_map(|p| p.file_name().and_then(|s| s.to_str()).map(str::to_string))
        .filter(|n| n.to_ascii_uppercase().contains("ASUS"))
        .take(8)
        .collect();
    let icc_summary = if icc_names.is_empty() {
        format!("{} system ICC/ICM profiles installed", state.icc_profiles.len())
    } else {
        format!("ASUS profiles: {}", icc_names.join(", "))
    };
    let icc_rows = vec![
        row(
            "Install Color Profile (.icc / .icm)",
            hint(icc_summary),
            div()
                .flex()
                .gap(px(6.))
                .child(button("icc-refresh", "Refresh", Variant::Normal, false, on_daemon(d, |st, _| {
                    st.worker.send(WorkerCommand::RefreshIccProfiles);
                })))
                .child(button("icc-install", "Install Profile…", Variant::Normal, false, move |_, cx| {
                    let rx = cx.prompt_for_paths(PathPromptOptions { files: true, directories: false, multiple: false, prompt: None });
                    let w = worker_icc.clone();
                    cx.spawn(async move |_| {
                        if let Ok(Ok(Some(paths))) = rx.await
                            && let Some(path) = paths.into_iter().next()
                        {
                            w.send(WorkerCommand::InstallIccProfile { path });
                        }
                    })
                    .detach();
                })),
        )
        .into_any_element(),
        row(
            "Hardware Calibration Tool",
            hint(if cfg!(windows) {
                "Launches installed ASUS ProArt Calibration or ProArtCaliContrO utility."
            } else {
                "External ASUS calibration binary is Windows-only; use DisplayCAL on Linux."
            }),
            button("proart-cal", "Launch Calibration", Variant::Normal, !cfg!(windows), on_daemon(d, move |st, _| {
                st.worker.send(WorkerCommand::LaunchProArtCalibration { index: active });
            })),
        )
        .into_any_element(),
    ];
    cards.push(card("ICC Profiles & Calibration", icc_rows).into_any_element());

    // ---- ASUS ProArt CaliContrO MCA02 Dial ----
    let mut dial_rows = vec![
        row(
            "CaliContrO MCA02 Dial",
            hint(match &state.dial {
                Some(info) => format!(
                    "Connected · FW {} · UUID {}",
                    info.firmware.as_deref().unwrap_or("?"),
                    info.uuid.as_deref().unwrap_or("?")
                ),
                None => "Not detected (USB VID 0x0B05 PID 0x1CE0).".into(),
            }),
            button("dial-refresh", "Refresh", Variant::Normal, false, on_daemon(d, |st, _| {
                st.worker.send(WorkerCommand::RefreshDial);
            })),
        )
        .into_any_element(),
    ];
    if let Some(info) = &state.dial {
        let mode_opts: Vec<(String, String)> = [
            DialMode::CaliContrO,
            DialMode::AsusRadial,
            DialMode::MicrosoftRadial,
            DialMode::Calibration,
        ]
        .into_iter()
        .map(|m| ((m as u8).to_string(), m.label().to_string()))
        .collect();
        let cur_mode = (info.mode as u8).to_string();
        let vib = info.vibration;
        let pick_mode: Callback<String> = {
            let d = d.clone();
            Rc::new(move |v: String, _, cx| {
                if let Some(mode) = v.parse::<u8>().ok().and_then(DialMode::from_raw) {
                    d.update(cx, |st, _| st.worker.send(WorkerCommand::SetDialMode { mode }));
                }
            })
        };
        dial_rows.push(
            row(
                "Dial Operating Mode",
                hint("Monitor OSD mode bridges dial wheel & 5-way stick directly to VCP 0xEB."),
                segmented("dial-mode", &mode_opts, Some(cur_mode.as_str()), false, pick_mode),
            )
            .into_any_element(),
        );
        dial_rows.push(
            row(
                "Haptic Vibration",
                None,
                switch("dial-vib", vib, false, on_daemon(d, move |st, _| {
                    st.worker.send(WorkerCommand::SetDialVibration { on: !vib });
                })),
            )
            .into_any_element(),
        );
    }
    cards.push(card("ProArt CaliContrO MCA02", dial_rows).into_any_element());
    cards
}
