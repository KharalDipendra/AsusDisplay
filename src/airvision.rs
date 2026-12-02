//! AirVision / ROG XREAL R1 Dock (`_D` model suffix) DDC/CI VCP support
//! reverse engineered from `AirVisionVCPCode.cs` & `AirVisionDockVCPProtocol.cs`.

use crate::features::{Feature, c, choices};

/// Returns spatial features exposed on AirVision / XREAL R1 Dock devices (`model.contains("_D")`).
pub fn dock_features() -> Vec<Feature> {
    vec![
        Feature::slider("electrochromic", "Electrochromic Dimming", 0x83, "Spatial"),
        Feature::slider("screen-size", "Virtual Screen Size", 0x7C, "Spatial"),
        Feature::slider("screen-distance", "Screen Distance", 0x7D, "Spatial"),
        Feature::slider("level-roll", "Screen Leveling Roll", 0x67, "Spatial"),
        Feature::slider("level-yaw", "Screen Leveling Yaw", 0x68, "Spatial"),
        Feature::slider("level-pitch", "Screen Leveling Pitch", 0x69, "Spatial"),
        Feature::slider("text-opt", "Text Optimization", 0x81, "Spatial"),
        Feature::choose(
            "side-view",
            "Side View",
            0x79,
            "Spatial",
            choices(&[(0, "off", "Off"), (1, "right", "Right Side"), (2, "left", "Left Side")]),
        ),
        Feature::choose(
            "3d-mode",
            "3D Mode",
            0x7A,
            "Spatial",
            choices(&[(0, "off", "Off"), (1, "half-sbs", "Half SBS"), (2, "full-sbs", "Full SBS"), (3, "instant-3d", "Instant 3D")]),
        ),
        Feature::choose(
            "3d-effect",
            "3D Effect",
            0x85,
            "Spatial",
            choices(&[(0, "off", "Off"), (1, "soft", "Soft"), (2, "natural", "Natural"), (3, "enhanced", "Enhanced"), (4, "extreme", "Extreme")]),
        ),
        Feature::choose(
            "aspect-ratio",
            "Aspect Ratio",
            0xD3,
            "Spatial",
            vec![
                c(1, "1-1", "1:1"),
                c(3, "4-3", "4:3"),
                c(4, "5-4", "5:4"),
                c(5, "16-9", "16:9"),
                c(7, "21-9", "21:9"),
                c(8, "32-9", "32:9"),
                c(21, "9-16", "9:16"),
                c(25, "16-18", "16:18"),
            ],
        ),
        Feature::toggle("spatial-auto-transparency", "Auto Transparency", 0x0020, "Spatial"),
        Feature::toggle("spatial-overclocking", "Overclocking", 0x0040, "Spatial"),
        Feature::toggle("spatial-stabilizer", "Spatial Stabilizer", 0x0080, "Spatial"),
        Feature::toggle("spatial-lock", "Spatial Lock", 0x0400, "Spatial"),
        Feature::toggle("spatial-frame-boost", "Frame-rate Boost", 0x0800, "Spatial"),
    ]
}
