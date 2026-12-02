//! Dynamic UI themes (Rosé Pine default, ROG, Standard, ProArt, and Auto-by-monitor).

use std::sync::atomic::{AtomicU8, Ordering};

use asusdisplay::ProductLine;
use gpui::{Rgba, rgb, rgba};
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum AppTheme {
    #[default]
    RosePine,
    Rog,
    Standard,
    ProArt,
    Auto,
}

impl AppTheme {
    pub const ALL: [Self; 5] = [Self::RosePine, Self::Rog, Self::Standard, Self::ProArt, Self::Auto];

    pub fn id(self) -> &'static str {
        match self {
            Self::RosePine => "rose-pine",
            Self::Rog => "rog",
            Self::Standard => "standard",
            Self::ProArt => "proart",
            Self::Auto => "auto",
        }
    }

    pub fn parse(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "rog" => Self::Rog,
            "standard" => Self::Standard,
            "proart" => Self::ProArt,
            "auto" => Self::Auto,
            _ => Self::RosePine,
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::RosePine => "Rosé Pine",
            Self::Rog => "ROG",
            Self::Standard => "Standard",
            Self::ProArt => "ProArt",
            Self::Auto => "Auto",
        }
    }
}

static ACTIVE_PALETTE: AtomicU8 = AtomicU8::new(0);

pub fn set_active_theme(theme: AppTheme, line: ProductLine) {
    let resolved = match theme {
        AppTheme::RosePine => 0,
        AppTheme::Rog => 1,
        AppTheme::Standard => 2,
        AppTheme::ProArt => 3,
        AppTheme::Auto => match line {
            ProductLine::Gaming => 1,
            ProductLine::ProArt => 3,
            _ => 2,
        },
    };
    ACTIVE_PALETTE.store(resolved, Ordering::Relaxed);
}

fn pal() -> u8 {
    ACTIVE_PALETTE.load(Ordering::Relaxed)
}

pub fn base() -> Rgba {
    match pal() {
        1 => rgb(0x121216), // ROG dark
        2 => rgb(0x161920), // Standard dark slate
        3 => rgb(0x151515), // ProArt neutral studio charcoal
        _ => rgb(0x191724), // Rosé Pine
    }
}
pub fn surface() -> Rgba {
    match pal() {
        1 => rgb(0x1b1b22),
        2 => rgb(0x1e232d),
        3 => rgb(0x1e1e1e),
        _ => rgb(0x1f1d2e),
    }
}
pub fn overlay() -> Rgba {
    match pal() {
        1 => rgb(0x25242f),
        2 => rgb(0x272d3a),
        3 => rgb(0x292929),
        _ => rgb(0x26233a),
    }
}
pub fn hover() -> Rgba {
    match pal() {
        1 => rgb(0x2f2530),
        2 => rgb(0x303848),
        3 => rgb(0x333333),
        _ => rgb(0x2a273f),
    }
}
pub fn border() -> Rgba {
    match pal() {
        1 => rgb(0x472831),
        2 => rgb(0x384457),
        3 => rgb(0x3d3d3d),
        _ => rgb(0x403d52),
    }
}
pub fn text() -> Rgba {
    match pal() {
        3 => rgb(0xf0f0f0),
        _ => rgb(0xe0def4),
    }
}
pub fn subtle() -> Rgba {
    match pal() {
        1 | 2 => rgb(0x9ea7b8),
        3 => rgb(0xa6a6a6),
        _ => rgb(0x908caa),
    }
}
pub fn muted() -> Rgba {
    match pal() {
        3 => rgb(0x757575),
        _ => rgb(0x6e6a86),
    }
}
pub fn accent() -> Rgba {
    match pal() {
        1 => rgb(0xff3b5c), // ROG crimson
        2 => rgb(0x52a8ff), // ASUS Standard blue
        3 => rgb(0xd4af37), // ProArt gold
        _ => rgb(0xc4a7e7),
    }
}
pub fn accent_soft() -> Rgba {
    match pal() {
        1 => rgba(0xff3b5c2e),
        2 => rgba(0x52a8ff2e),
        3 => rgba(0xd4af372e),
        _ => rgba(0xc4a7e72e),
    }
}
pub fn foam() -> Rgba {
    rgb(0x9ccfd8)
}
pub fn gold() -> Rgba {
    rgb(0xf6c177)
}
pub fn love() -> Rgba {
    rgb(0xeb6f92)
}
pub fn love_soft() -> Rgba {
    rgba(0xeb6f922e)
}
pub fn backdrop() -> Rgba {
    rgba(0x0e0d16b3)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn theme_parse_and_palette_switching() {
        assert_eq!(AppTheme::ALL.len(), 5);
        for t in AppTheme::ALL {
            assert_eq!(AppTheme::parse(t.id()), t);
            assert!(!t.label().is_empty());
        }
        set_active_theme(AppTheme::Auto, ProductLine::Gaming);
        assert_eq!(accent(), rgb(0xff3b5c));
        set_active_theme(AppTheme::Auto, ProductLine::ProArt);
        assert_eq!(accent(), rgb(0xd4af37));
        set_active_theme(AppTheme::RosePine, ProductLine::MainStream);
        assert_eq!(base(), rgb(0x191724));
    }
}
