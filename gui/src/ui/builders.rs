//! Ergonomic declarative builders reducing page boilerplate across `gui/src/pages/`.

use gpui::{AnyElement, App, Div, ElementId, FontWeight, IntoElement, ParentElement, Pixels, Rgba, SharedString, Styled, Window, div, px};

use crate::theme::{self, tokens};
use crate::ui::components::{Callback, Variant, button, dropdown, row, segmented, slider, switch};

pub const DEFAULT_DROPDOWN_WIDTH: f32 = 200.0;

pub fn hbox(gap: f32) -> Div { div().flex().items_center().gap(px(gap)) }
pub fn vbox(gap: f32) -> Div { div().flex().flex_col().gap(px(gap)) }
pub fn hint(text: impl Into<SharedString>) -> Option<(SharedString, Rgba)> { Some((text.into(), theme::subtle())) }
pub fn warn_hint(text: impl Into<SharedString>) -> Option<(SharedString, Rgba)> { Some((text.into(), theme::gold())) }
pub fn err_hint(text: impl Into<SharedString>) -> Option<(SharedString, Rgba)> { Some((text.into(), theme::love())) }

pub fn badge(label: impl Into<SharedString>, color: Rgba) -> AnyElement {
    div().px(px(tokens::SPACE_2)).py(px(2.)).rounded_full().bg(theme::overlay())
        .border_1().border_color(theme::border_subtle()).text_size(px(tokens::TYPE_META))
        .font_weight(FontWeight::MEDIUM).text_color(color).child(label.into()).into_any_element()
}

pub fn section_header(title: impl Into<SharedString>) -> AnyElement {
    div().px(px(tokens::SPACE_1)).text_size(px(tokens::TYPE_SECTION)).font_weight(FontWeight::SEMIBOLD)
        .text_color(theme::subtle()).child(title.into().to_uppercase()).into_any_element()
}

pub fn opts(pairs: &[(&str, &str)]) -> Vec<(String, String)> {
    pairs.iter().map(|(v, l)| ((*v).to_string(), (*l).to_string())).collect()
}

pub fn switch_row(id: impl Into<ElementId>, label: impl Into<SharedString>, sub: Option<(SharedString, Rgba)>, on: bool, disabled: bool, on_toggle: impl Fn(&mut Window, &mut App) + 'static) -> AnyElement {
    row(label, sub, switch(id, on, disabled, on_toggle)).into_any_element()
}

#[allow(clippy::too_many_arguments)]
pub fn button_row(id: impl Into<ElementId>, label: impl Into<SharedString>, sub: Option<(SharedString, Rgba)>, btn_label: impl Into<SharedString>, variant: Variant, disabled: bool, on_click: impl Fn(&mut Window, &mut App) + 'static) -> AnyElement {
    row(label, sub, button(id, btn_label, variant, disabled, on_click)).into_any_element()
}

pub fn value_row(label: impl Into<SharedString>, sub: Option<(SharedString, Rgba)>, value: impl Into<SharedString>, color: Rgba) -> AnyElement {
    row(label, sub, div().text_size(px(tokens::TYPE_NUM)).text_color(color).child(value.into())).into_any_element()
}

#[allow(clippy::too_many_arguments)]
pub fn slider_row(id: impl Into<SharedString>, label: impl Into<SharedString>, sub: Option<(SharedString, Rgba)>, value: u16, max: u16, readout: Option<String>, disabled: bool, on_change: Callback<u16>) -> AnyElement {
    row(label, sub, slider(id, value, max, readout, disabled, on_change)).into_any_element()
}

#[allow(clippy::too_many_arguments)]
pub fn segmented_row<V: AsRef<str>, L: AsRef<str>>(id: &str, label: impl Into<SharedString>, sub: Option<(SharedString, Rgba)>, options: &[(V, L)], selected: Option<&str>, disabled: bool, on_select: Callback<String>) -> AnyElement {
    row(label, sub, segmented(id, options, selected, disabled, on_select)).into_any_element()
}

#[allow(clippy::too_many_arguments)]
pub fn dropdown_row<V: AsRef<str>, L: AsRef<str>>(id: &str, label: impl Into<SharedString>, sub: Option<(SharedString, Rgba)>, options: &[(V, L)], selected: Option<&str>, open: bool, disabled: bool, on_open: Callback<bool>, on_select: Callback<String>) -> AnyElement {
    dropdown_row_sized(id, label, sub, options, selected, open, disabled, px(DEFAULT_DROPDOWN_WIDTH), "Select…", on_open, on_select)
}

#[allow(clippy::too_many_arguments)]
pub fn dropdown_row_sized<V: AsRef<str>, L: AsRef<str>>(id: &str, label: impl Into<SharedString>, sub: Option<(SharedString, Rgba)>, options: &[(V, L)], selected: Option<&str>, open: bool, disabled: bool, width: Pixels, placeholder: &'static str, on_open: Callback<bool>, on_select: Callback<String>) -> AnyElement {
    row(label, sub, dropdown(id, options, selected, open, disabled, width, placeholder, on_open, on_select)).into_any_element()
}
