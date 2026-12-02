use gpui::{AnyElement, IntoElement, ParentElement, Styled, div, px};

use asusdisplay::multiframe::{layout_name, layout_zones};
use asusdisplay::os_controls::ScreenRect;

use crate::app::{DaemonState, MainView, hint, on_daemon};
use crate::components::{Variant, button, card, row, switch};
use crate::worker::WorkerCommand;

pub fn render(view_ref: &MainView, state: &DaemonState) -> Vec<AnyElement> {
    let d = &view_ref.daemon;
    let cfg = state.multiframe.clone();
    let enabled = cfg.enabled;

    let display_idx = state
        .os_displays
        .iter()
        .position(|od| {
            state.monitors.get(state.active).is_some_and(|m| {
                od.id.split('#').next().unwrap_or(&od.id).eq_ignore_ascii_case(m.id.split('#').next().unwrap_or(&m.id))
            })
        })
        .unwrap_or(0);
    let active_wa = state.os_displays.get(display_idx).map(|d| d.work_area);

    let cfg_toggle = cfg.clone();
    let drag_hint = if cfg!(windows) {
        "Drag any window to the top bar zone to snap into your pinned layout."
    } else {
        "Click Zone buttons below to snap (requires X11 wmctrl/xdotool or Hyprland)."
    };

    let general = vec![
        row(
            "Enable Drag-to-Snap (MultiFrame)",
            hint(drag_hint),
            switch("mf-enabled", enabled, false, on_daemon(d, move |st, cx| {
                let mut next = cfg_toggle.clone();
                next.enabled = !enabled;
                st.update_multiframe(next, cx);
            })),
        )
        .into_any_element(),
        row(
            "Identify Monitors",
            hint("Flashes monitor number badges (1, 2, ...) on each display."),
            button("mf-identify", "Identify Monitors", Variant::Normal, state.os_displays.is_empty(), on_daemon(d, |st, _| {
                st.identify_monitors();
            })),
        )
        .into_any_element(),
        row(
            "Pinned Favorite Layouts",
            hint(format!(
                "Slot 1: {} · Slot 2: {} · Slot 3: {}",
                layout_name(cfg.favorites[0]),
                layout_name(cfg.favorites[1]),
                layout_name(cfg.favorites[2])
            )),
            div().text_size(px(12.)).text_color(crate::theme::subtle()).child("Top-bar drop target uses Slot 1"),
        )
        .into_any_element(),
    ];

    let mut template_rows = Vec::new();
    for id in 1u8..=13 {
        let zones = active_wa.map_or_else(
            || {
                vec![
                    ScreenRect { x: 0, y: 0, width: 0, height: 0 };
                    if (7..=12).contains(&id) { 3 } else if id == 13 { 4 } else { 2 }
                ]
            },
            |wa| layout_zones(id, wa),
        );
        let zone_count = zones.len();
        let is_fav1 = cfg.favorites[0] == id;
        let cfg_pin = cfg.clone();

        let controls = div()
            .flex()
            .flex_wrap()
            .items_center()
            .justify_end()
            .gap(px(6.))
            .child(button(
                ("mf-pin", usize::from(id)),
                if is_fav1 { "Primary ★" } else { "Set Primary" },
                if is_fav1 { Variant::Primary } else { Variant::Normal },
                false,
                on_daemon(d, move |st, cx| {
                    let mut next = cfg_pin.clone();
                    next.favorites[0] = id;
                    st.update_multiframe(next, cx);
                }),
            ))
            .children((0..zone_count).map(|z| {
                let d_snap = d.clone();
                button(
                    gpui::SharedString::from(format!("mf-snap-{id}-{z}")),
                    format!("Z{}", z + 1),
                    Variant::Normal,
                    state.os_displays.is_empty(),
                    move |_, cx| {
                        d_snap.update(cx, |st, _| {
                            st.worker.send(WorkerCommand::SnapActiveZone {
                                display_idx,
                                layout: id,
                                zone: z,
                            });
                        });
                    },
                )
            }));

        template_rows.push(
            row(
                format!("{id:02}. {}", layout_name(id)),
                hint(format!("{zone_count} snap zones")),
                controls,
            )
            .into_any_element(),
        );
    }

    vec![
        card("MultiFrame Window Snapping", general).into_any_element(),
        card("13 Layout Templates", template_rows).into_any_element(),
    ]
}
