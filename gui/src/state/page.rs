//! 14-page navigation metadata, icon/i18n/scope table, bitmask visibility, and feature-to-page routing.
use asusdisplay::ProductLine;
use crate::theme::{assets::*, i18n::{UiLanguage, tr_idx}};
use crate::worker::{FeatureState, MonitorInfo};

pub const HIDDEN_FEATURES: [&str; 2] = ["vcp-version", "osd"];
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PageScope { Monitor, App }

#[repr(u8)]
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Page {
    Picture = 0, Color = 1, Gaming = 2, OledCare = 3, Spatial = 4, Inputs = 5, ProArt = 6,
    ZenScreen = 7, System = 8, MultiScreen = 9, Profiles = 10, HotKeys = 11, LightBar = 12, Settings = 13,
}

const PAGE_META: [(&str, usize, &[u8], PageScope); 14] = [
    ("picture", 0, ICON_SUN, PageScope::Monitor), ("color", 1, ICON_DROP, PageScope::Monitor), ("gaming", 2, ICON_CROSSHAIR, PageScope::Monitor),
    ("oled", 3, ICON_SHIELD, PageScope::Monitor), ("spatial", 4, ICON_GLASSES, PageScope::Monitor), ("inputs", 5, ICON_PIP, PageScope::Monitor),
    ("proart", 10, ICON_DIAL, PageScope::Monitor), ("zenscreen", 11, ICON_BATTERY, PageScope::Monitor), ("system", 8, ICON_MONITOR, PageScope::Monitor),
    ("multiscreen", 6, ICON_GRID, PageScope::App), ("profiles", 12, ICON_LAYERS, PageScope::App), ("hotkeys", 7, ICON_KEYBOARD, PageScope::App),
    ("lightbar", 9, ICON_LIGHTBAR, PageScope::App), ("settings", 13, ICON_GEAR, PageScope::App),
];

impl Page {
    pub const ALL: [Page; 14] = [Self::Picture, Self::Color, Self::Gaming, Self::OledCare, Self::Spatial, Self::Inputs, Self::ProArt, Self::ZenScreen, Self::System, Self::MultiScreen, Self::Profiles, Self::HotKeys, Self::LightBar, Self::Settings];
    #[inline] pub const fn bit(self) -> u16 { 1u16 << (self as u8) }
    #[inline] pub fn i18n_key(self) -> &'static str { PAGE_META[self as usize].0 }
    #[inline] pub fn label(self, lang: UiLanguage) -> &'static str { tr_idx(lang, PAGE_META[self as usize].1) }
    #[inline] pub fn icon(self) -> &'static [u8] { PAGE_META[self as usize].2 }
    #[inline] pub fn scope(self) -> PageScope { PAGE_META[self as usize].3 }
    pub fn parse(s: &str) -> Option<Page> {
        Some(match s.trim().to_ascii_lowercase().as_str() {
            "picture" => Self::Picture, "color" | "colour" => Self::Color, "gaming" => Self::Gaming,
            "oled" | "oled-care" | "oledcare" => Self::OledCare, "spatial" | "glasses" | "airvision" => Self::Spatial,
            "inputs" | "input" => Self::Inputs, "multiscreen" | "multiframe" | "multi-screen" => Self::MultiScreen,
            "hotkeys" | "hotkey" => Self::HotKeys, "system" => Self::System, "lightbar" | "light-bar" => Self::LightBar,
            "proart" | "calibration" | "dial" => Self::ProArt, "zenscreen" | "battery" => Self::ZenScreen,
            "profiles" | "profile" => Self::Profiles, "settings" | "setting" => Self::Settings, _ => return None,
        })
    }
    pub fn is_visible(self, mon: Option<&MonitorInfo>, feats: &[FeatureState], lb: bool, dial: bool) -> bool {
        match self {
            Self::Picture | Self::MultiScreen | Self::HotKeys | Self::Profiles | Self::Settings => true,
            Self::LightBar => lb, Self::Spatial => mon.is_some_and(|m| m.is_dock),
            Self::ZenScreen => mon.is_some_and(|m| m.product_line == ProductLine::Portable),
            Self::ProArt => mon.is_some_and(|m| m.product_line == ProductLine::ProArt || m.is_self_calibration) || dial,
            _ => feats.iter().any(|f| page_of(f) == self && !HIDDEN_FEATURES.contains(&f.key)),
        }
    }
}

pub fn compute_visible_mask(mon: Option<&MonitorInfo>, feats: &[FeatureState], lb: bool, dial: bool) -> u16 {
    Page::ALL.into_iter().fold(0u16, |m, p| if p.is_visible(mon, feats, lb, dial) { m | p.bit() } else { m })
}
pub fn page_of(f: &FeatureState) -> Page {
    match (f.key, f.group) {
        ("input" | "kvm", _) | (_, "PIP") => Page::Inputs, (_, "Picture" | "HDR") => Page::Picture, (_, "Color") => Page::Color,
        (_, "Gaming" | "GamePlus") => Page::Gaming, (_, "OLED Care") => Page::OledCare, (_, "Spatial") => Page::Spatial, _ => Page::System,
    }
}
pub fn section_of(f: &FeatureState) -> &'static str {
    match (f.key, f.group) { ("input" | "kvm", _) => "Input", (_, "PIP") => "Picture in Picture", (_, "OSD") => "On-Screen Menu", (_, "Info") => "About This Monitor", (_, g) => g }
}

#[cfg(test)]
mod tests {
    use std::collections::HashSet;
    use super::*;
    use crate::theme::i18n;
    #[test]
    fn all_14_pages_have_unique_keys_icons_bits_and_parse_round_trip() {
        let (mut keys, mut icons, mut bits) = (HashSet::new(), HashSet::new(), HashSet::new());
        for (i, p) in Page::ALL.into_iter().enumerate() {
            assert_eq!(p as usize, i);
            assert!(keys.insert(p.i18n_key()) && icons.insert(p.icon().as_ptr()) && bits.insert(p.bit()) && Page::parse(p.i18n_key()) == Some(p));
            for l in UiLanguage::ALL { assert_eq!(p.label(l), i18n::tr(l, p.i18n_key())); }
        }
        assert_eq!((Page::parse("oled-care"), Page::parse("multiframe"), Page::parse("colour"), Page::parse("nope")), (Some(Page::OledCare), Some(Page::MultiScreen), Some(Page::Color), None));
    }
}
