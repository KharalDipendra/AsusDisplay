//! Dynamic WCAG 2.1 AA + SC 1.4.11 verified UI themes (Rosé Pine, Rosé Pine Light, ROG, Standard, ProArt, Auto) and text rendering modes.

pub mod assets;
pub mod i18n;
pub mod tokens;

use std::sync::atomic::{AtomicU8, Ordering};

use asusdisplay::ProductLine;
use gpui::{Rgba, TextRenderingMode, rgb, rgba};
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum AppTheme {
    #[default]
    RosePine,
    #[serde(rename = "rose-pine-light", alias = "rose-pine-dawn", alias = "dawn")]
    RosePineLight,
    Rog,
    Standard,
    #[serde(rename = "proart", alias = "pro-art")]
    ProArt,
    Auto,
}

impl AppTheme {
    pub const ALL: [Self; 6] = [Self::RosePine, Self::RosePineLight, Self::Rog, Self::Standard, Self::ProArt, Self::Auto];

    pub fn id(self) -> &'static str {
        match self { Self::RosePine => "rose-pine", Self::RosePineLight => "rose-pine-light", Self::Rog => "rog", Self::Standard => "standard", Self::ProArt => "proart", Self::Auto => "auto" }
    }

    pub fn parse(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "rose-pine-light" | "rose-pine-dawn" | "dawn" => Self::RosePineLight,
            "rog" => Self::Rog, "standard" => Self::Standard, "proart" | "pro-art" => Self::ProArt, "auto" => Self::Auto, _ => Self::RosePine,
        }
    }

    pub fn label(self) -> &'static str {
        match self { Self::RosePine => "Rosé Pine", Self::RosePineLight => "Rosé Light", Self::Rog => "ROG", Self::Standard => "Standard", Self::ProArt => "ProArt", Self::Auto => "Auto" }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum TextRendering {
    Auto,
    #[default]
    Grayscale,
    Subpixel,
}

impl TextRendering {
    pub const ALL: [Self; 3] = [Self::Grayscale, Self::Subpixel, Self::Auto];

    pub fn id(self) -> &'static str {
        match self { Self::Auto => "auto", Self::Grayscale => "grayscale", Self::Subpixel => "subpixel" }
    }

    pub fn parse(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "auto" | "default" => Self::Auto, "subpixel" | "cleartype" => Self::Subpixel, _ => Self::Grayscale,
        }
    }

    pub fn label(self) -> &'static str {
        match self { Self::Auto => "System", Self::Grayscale => "Smooth", Self::Subpixel => "ClearType" }
    }

    pub fn to_gpui(self) -> TextRenderingMode {
        match self { Self::Auto => TextRenderingMode::PlatformDefault, Self::Grayscale => TextRenderingMode::Grayscale, Self::Subpixel => TextRenderingMode::Subpixel }
    }
}

#[derive(Clone, Copy)]
struct Palette {
    base: u32, surface: u32, overlay: u32, hover: u32, border_subtle: u32, border_control: u32,
    text: u32, subtle: u32, muted: u32, accent: u32, accent_soft: u32, accent_hover: u32,
    foam: u32, gold: u32, love: u32, love_soft: u32, love_hover: u32,
}

const PALETTES: [Palette; 5] = [
    // 0: Rosé Pine
    Palette {
        base: 0x161420, surface: 0x1f1d2e, overlay: 0x28253d, hover: 0x312e4a, border_subtle: 0x343148, border_control: 0x726e8c,
        text: 0xeae8f8, subtle: 0xa8a4c2, muted: 0x908cae, accent: 0xc4a7e7, accent_soft: 0xc4a7e724, accent_hover: 0xc4a7e738,
        foam: 0x9ccfd8, gold: 0xf6c177, love: 0xf488a8, love_soft: 0xf488a824, love_hover: 0xf488a838,
    },
    // 1: ROG
    Palette {
        base: 0x101014, surface: 0x191920, overlay: 0x23222d, hover: 0x2c2633, border_subtle: 0x35252d, border_control: 0x806671,
        text: 0xeeedf6, subtle: 0xa7b0c2, muted: 0x8e95a8, accent: 0xff6b84, accent_soft: 0xff3b5c24, accent_hover: 0xff3b5c38,
        foam: 0x9ccfd8, gold: 0xf6c177, love: 0xf488a8, love_soft: 0xf488a824, love_hover: 0xf488a838,
    },
    // 2: Standard
    Palette {
        base: 0x12161d, surface: 0x1b212b, overlay: 0x242c39, hover: 0x2c3647, border_subtle: 0x313c4f, border_control: 0x6a7992,
        text: 0xebeff7, subtle: 0xa4afc2, muted: 0x8b97ab, accent: 0x6bb8ff, accent_soft: 0x52a8ff24, accent_hover: 0x52a8ff38,
        foam: 0x9ccfd8, gold: 0xf6c177, love: 0xf68fab, love_soft: 0xf68fab24, love_hover: 0xf68fab38,
    },
    // 3: ProArt
    Palette {
        base: 0x121212, surface: 0x1c1c1c, overlay: 0x262626, hover: 0x303030, border_subtle: 0x333333, border_control: 0x707070,
        text: 0xf2f2f2, subtle: 0xb0b0b0, muted: 0x949494, accent: 0xdcb848, accent_soft: 0xd4af3724, accent_hover: 0xd4af3738,
        foam: 0x9ccfd8, gold: 0xf6c177, love: 0xf48ba9, love_soft: 0xf48ba924, love_hover: 0xf48ba938,
    },
    // 4: Rosé Pine Light (Dawn)
    Palette {
        base: 0xfaf4ed, surface: 0xfffaf3, overlay: 0xf2e9e1, hover: 0xebe0d6, border_subtle: 0xdfdad9, border_control: 0x8b849e,
        text: 0x332e4a, subtle: 0x575279, muted: 0x625c82, accent: 0x6b4f91, accent_soft: 0x6b4f911c, accent_hover: 0x6b4f912c,
        foam: 0x286983, gold: 0x945b0b, love: 0xa52b50, love_soft: 0xa52b5018, love_hover: 0xa52b5026,
    },
];

static ACTIVE_PALETTE: AtomicU8 = AtomicU8::new(0);

pub fn set_active_theme(theme: AppTheme, line: ProductLine) {
    let idx = match theme {
        AppTheme::RosePine => 0,
        AppTheme::RosePineLight => 4,
        AppTheme::Rog => 1,
        AppTheme::Standard => 2,
        AppTheme::ProArt => 3,
        AppTheme::Auto => match line { ProductLine::Gaming => 1, ProductLine::ProArt => 3, _ => 2 },
    };
    ACTIVE_PALETTE.store(idx, Ordering::Relaxed);
}

#[inline]
fn pal() -> &'static Palette { &PALETTES[(ACTIVE_PALETTE.load(Ordering::Relaxed) as usize).min(PALETTES.len() - 1)] }

/// Active theme `(surface, text, accent)` as `0xRRGGBB` for native OS overlays.
#[cfg_attr(not(windows), allow(dead_code))]
pub fn palette_rgb_u32() -> (u32, u32, u32) { let p = pal(); (p.surface, p.text, p.accent) }

macro_rules! pal_colors {
    ($($fn_name:ident => $conv:ident($field:ident)),* $(,)?) => {
        $(pub fn $fn_name() -> Rgba { $conv(pal().$field) })*
    };
}

pal_colors!(
    base => rgb(base), surface => rgb(surface), overlay => rgb(overlay), hover => rgb(hover),
    border_subtle => rgb(border_subtle), border_control => rgb(border_control),
    text => rgb(text), subtle => rgb(subtle), muted => rgb(muted),
    accent => rgb(accent), accent_soft => rgba(accent_soft), accent_hover => rgba(accent_hover),
    focus_ring => rgb(accent), foam => rgb(foam), gold => rgb(gold),
    love => rgb(love), love_soft => rgba(love_soft), love_hover => rgba(love_hover),
);

pub fn backdrop() -> Rgba { if ACTIVE_PALETTE.load(Ordering::Relaxed) == 4 { rgba(0x332e4a52) } else { rgba(0x0e0d16b3) } }

#[cfg(test)]
mod tests {
    use super::*;

    fn split_rgb(c: u32) -> (f64, f64, f64) { (((c >> 16) & 0xff) as f64, ((c >> 8) & 0xff) as f64, (c & 0xff) as f64) }
    fn composite(fg: u32, bg: u32) -> (f64, f64, f64) {
        let (r, g, b, a) = (((fg >> 24) & 0xff) as f64, ((fg >> 16) & 0xff) as f64, ((fg >> 8) & 0xff) as f64, (fg & 0xff) as f64 / 255.0);
        let (br, bgc, bb) = split_rgb(bg);
        (r * a + br * (1.0 - a), g * a + bgc * (1.0 - a), b * a + bb * (1.0 - a))
    }
    fn lin(ch: f64) -> f64 { let s = ch / 255.0; if s <= 0.04045 { s / 12.92 } else { ((s + 0.055) / 1.055).powf(2.4) } }
    fn contrast(c1: (f64, f64, f64), c2: (f64, f64, f64)) -> f64 {
        let lum = |(r, g, b)| 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b);
        let (l1, l2) = (lum(c1), lum(c2));
        (l1.max(l2) + 0.05) / (l1.min(l2) + 0.05)
    }

    #[test]
    fn theme_round_trip_serde_and_auto_mapping() {
        assert_eq!(AppTheme::ALL.len(), 6);
        for t in AppTheme::ALL {
            assert_eq!(AppTheme::parse(t.id()), t);
            assert!(!t.label().is_empty());
            let j = serde_json::to_string(&t).unwrap();
            assert_eq!(j, format!("\"{}\"", t.id()));
            assert_eq!(serde_json::from_str::<AppTheme>(&j).unwrap(), t);
        }
        assert_eq!(AppTheme::parse("pro-art"), AppTheme::ProArt);
        assert_eq!(AppTheme::parse("dawn"), AppTheme::RosePineLight);
        assert_eq!(serde_json::from_str::<AppTheme>("\"pro-art\"").unwrap(), AppTheme::ProArt);
        assert_eq!(serde_json::from_str::<AppTheme>("\"rose-pine-dawn\"").unwrap(), AppTheme::RosePineLight);
        for (t, l, idx) in [(AppTheme::Auto, ProductLine::Gaming, 1), (AppTheme::Auto, ProductLine::ProArt, 3), (AppTheme::Auto, ProductLine::MainStream, 2), (AppTheme::RosePine, ProductLine::Unknown, 0), (AppTheme::RosePineLight, ProductLine::Unknown, 4)] {
            set_active_theme(t, l);
            assert_eq!(palette_rgb_u32(), (PALETTES[idx].surface, PALETTES[idx].text, PALETTES[idx].accent));
        }
        for r in TextRendering::ALL {
            assert_eq!(TextRendering::parse(r.id()), r);
            assert!(!r.label().is_empty());
            let j = serde_json::to_string(&r).unwrap();
            assert_eq!(serde_json::from_str::<TextRendering>(&j).unwrap(), r);
        }
    }

    #[test]
    fn wcag_2_1_aa_and_sc_1_4_11_exhaustive_contrast() {
        let names = ["RosePine", "Rog", "Standard", "ProArt", "RosePineLight"];
        for (idx, p) in PALETTES.iter().enumerate() {
            let n = names[idx];
            for (fnm, fg) in [("text", p.text), ("subtle", p.subtle), ("muted", p.muted), ("accent", p.accent), ("foam", p.foam), ("gold", p.gold), ("love", p.love)] {
                for (bnm, bg) in [("base", p.base), ("surface", p.surface), ("overlay", p.overlay)] {
                    assert!(contrast(split_rgb(fg), split_rgb(bg)) >= 4.5, "{n}: {fnm} on {bnm}");
                }
            }
            for (fnm, fg, fill) in [("accent", p.accent, p.accent_soft), ("accent", p.accent, p.accent_hover), ("love", p.love, p.love_soft), ("love", p.love, p.love_hover)] {
                for bg in [p.base, p.surface] { assert!(contrast(split_rgb(fg), composite(fill, bg)) >= 4.5, "{n}: {fnm}"); }
            }
            for bg in [p.base, p.surface] { assert!(contrast(split_rgb(p.border_control), split_rgb(bg)) >= 3.0, "{n}: border"); }
            assert!(contrast(split_rgb(p.base), split_rgb(p.accent)) >= 4.5, "{n}: switch ON");
            assert!(contrast(split_rgb(p.text), split_rgb(p.border_control)) >= 3.0, "{n}: switch OFF");
        }
    }
}
