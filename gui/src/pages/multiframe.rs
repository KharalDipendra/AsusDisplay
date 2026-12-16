//! MultiFrame window snapping page with 48x30px miniature zone schematics on all 13 templates.

use asusdisplay::multiframe::{layout_name, layout_zones};
use asusdisplay::os_controls::ScreenRect;
use gpui::{AnyElement, FontWeight, IntoElement, ParentElement, SharedString, Styled, div, px};

use crate::state::DaemonState;
use crate::theme::{self, tokens};
use crate::ui::builders::{hbox, hint, switch_row, value_row, vbox};
use crate::ui::components::{Variant, button, card, zone_thumbnail};
use crate::ui::shell::{MainView, on_daemon};
use crate::worker::OsCmd;

const FALLBACK_WA: ScreenRect = ScreenRect { x: 0, y: 0, width: 160, height: 100 };

pub fn render(vr: &MainView, state: &DaemonState) -> Vec<AnyElement> {
    let (d, on, primary) = (&vr.daemon, state.multiframe.enabled, state.multiframe.favorites[0]);
    let (display_idx, thumb_wa) = (state.active_os_display_index().unwrap_or(0), state.active_os_display().map_or(FALLBACK_WA, |disp| disp.work_area));
    let drag_hint = if cfg!(windows) { "Drag any window to the top bar zone to snap into your primary layout." } else { "Click Zone buttons below to snap (requires X11 wmctrl/xdotool or Hyprland)." };
    let general = vec![
        switch_row("mf-enabled", "Enable Drag-to-Snap (MultiFrame)", hint(drag_hint), on, false, on_daemon(d, move |st, cx| st.mutate_multiframe(|c| c.enabled = !on, cx))),
        value_row("Primary Layout", hint("Used as the top-bar drop target when dragging windows."), layout_name(primary), theme::text()),
    ];
    let templates: Vec<AnyElement> = (1u8..=13).map(|id| {
        let zones = layout_zones(id, thumb_wa);
        let (cnt, is_prim) = (zones.len(), primary == id);
        let controls = hbox(6.).flex_wrap().justify_end()
            .child(button(("mf-pin", usize::from(id)), if is_prim { "Primary ★" } else { "Set Primary" }, if is_prim { Variant::Primary } else { Variant::Normal }, false, on_daemon(d, move |st, cx| st.mutate_multiframe(|c| c.favorites[0] = id, cx))))
            .children((0..cnt).map(|z| button(SharedString::from(format!("mf-snap-{id}-{z}")), format!("Z{}", z + 1), Variant::Normal, state.os_displays.is_empty(), on_daemon(d, move |st, _| st.worker.os(OsCmd::SnapActiveZone { display_idx, layout: id, zone: z })))));
        div().flex().items_center().justify_between().min_h(px(tokens::ROW_MIN_HEIGHT)).gap(px(tokens::SPACE_6)).px(px(tokens::SPACE_4)).py(px(tokens::SPACE_3))
            .child(hbox(tokens::SPACE_3).flex_1().min_w(px(160.)).child(zone_thumbnail(&zones, thumb_wa)).child(
                vbox(2.).child(div().text_size(px(tokens::TYPE_BODY)).font_weight(FontWeight::MEDIUM).text_color(theme::text()).child(format!("{id:02}. {}", layout_name(id))))
                    .child(div().text_size(px(tokens::TYPE_META)).text_color(theme::subtle()).child(format!("{cnt} snap zones"))),
            ))
            .child(controls).into_any_element()
    }).collect();
    vec![card("MultiFrame Window Snapping", general).into_any_element(), card("13 Layout Templates", templates).into_any_element()]
}
