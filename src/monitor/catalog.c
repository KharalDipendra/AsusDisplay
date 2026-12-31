#include "catalog.h"
#include "codes.h"
#include <string.h>

// clang-format off
// ---- choices

static const Choice OFF_ON[] = {{0, "off", "Off"}, {1, "on", "On"}};

// MCCS counts the other way round.
static const Choice MUTED[] = {{2, "off", "Off"}, {1, "on", "On"}};
static const Choice POWER_STATES[] = {{1, "on", "On"}, {4, "standby", "Standby"}, {5, "off", "Off"}};
static const Choice RESETS[] = {{1, "reset", "Reset to defaults"}};

// Seen on an XG27AQDMES.
static const Choice COLOR_SPACES[] = {{0x00, "wide-gamut", "Wide Gamut"}, {0x01, "srgb", "sRGB"}, {0x02, "dci-p3", "DCI-P3"}};
static const Choice GAMMAS[] = {
    {0x50, "1.8", "1.8"}, {0x64, "2.0", "2.0"}, {0x78, "2.2", "2.2"}, {0x8C, "2.4", "2.4"}, {0x96, "2.5", "2.5"},
    {0xA0, "2.6", "2.6"},
};
static const Choice PROART_TEMPERATURES[] = {
    {0x04, "5000k", "5000K"}, {0x0E, "5500k", "5500K"}, {0x05, "6500k", "6500K"}, {0x06, "7500k", "7500K"},
    {0x08, "9300k", "9300K"}, {0x10, "12000k", "12000K"}, {0x0F, "p3-theater", "P3-Theater"},
    {0x11, "m-model", "M Model"},
};
static const Choice WARMTHS[] = {
    {0x05, "warm", "Warm"}, {0x06, "normal", "Normal"}, {0x08, "cool", "Cool"}, {0x0B, "user", "User"},
};
static const Choice TEMPERATURES[] = {
    {0x03, "4000k", "4000K"}, {0x04, "5000k", "5000K"}, {0x05, "6500k", "6500K"}, {0x06, "7500k", "7500K"},
    {0x07, "8200k", "8200K"}, {0x08, "9300k", "9300K"}, {0x09, "10000k", "10000K"}, {0x0B, "user", "User"},
    {0x0E, "5500k", "5500K"}, {0x0F, "6000k", "6000K"}, {0x10, "7000k", "7000K"}, {0x11, "8000k", "8000K"},
};
static const Choice PROART_PRESETS[] = {
    {0x01FF, "native", "Native"}, {0x05FF, "srgb", "sRGB"}, {0x08FF, "adobe-rgb", "Adobe RGB"},
    {0x09FF, "bt2020", "BT.2020"}, {0x0AFF, "dci-p3", "DCI-P3"}, {0x0BFF, "dicom", "DICOM"},
    {0x0EFF, "rec709", "Rec.709"}, {0x16FF, "user1", "User 1"}, {0x17FF, "user2", "User 2"},
    {0x1EFF, "user3", "User 3"}, {0x1FFF, "display-p3", "Display P3"}, {0x20FF, "m-model-p3", "M Model P3"},
    {0x18FF, "dicom-0", "DICOM 0 cd/m²"}, {0x19FF, "dicom-100", "DICOM 100 cd/m²"},
    {0x1AFF, "dicom-300", "DICOM 300 cd/m²"}, {0x1BFF, "dicom-500", "DICOM 500 cd/m²"},
    {0x1CFF, "dicom-50", "DICOM 50 cd/m²"}, {0x1DFF, "dicom-auto", "DICOM Auto"},
    {0x0F00, "hdr-pq-dci", "HDR PQ DCI Optimized"}, {0x0F01, "hdr-pq-dci-clip", "HDR PQ DCI Clip"},
    {0x0F02, "hdr-pq-dci-basic", "HDR PQ DCI Basic"}, {0x1000, "hdr-pq-bt2020", "HDR PQ BT.2020 Optimized"},
    {0x1001, "hdr-pq-bt2020-clip", "HDR PQ BT.2020 Clip"}, {0x1002, "hdr-pq-bt2020-basic", "HDR PQ BT.2020 Basic"},
    {0x1400, "hdr-pq", "HDR PQ Optimized"}, {0x1401, "hdr-pq-clip", "HDR PQ Clip"},
    {0x1402, "hdr-pq-basic", "HDR PQ Basic"}, {0x1303, "dolby-dark", "Dolby Vision Dark"},
    {0x1304, "dolby-bright", "Dolby Vision Bright"}, {0x11FF, "hdr-hlg-bt2100", "HDR HLG BT.2100"},
    {0x12FF, "hdr-hlg-dci", "HDR HLG DCI"},
};
static const Choice HDR_MODES[] = {
    {0x0000, "off", "Off / no HDR signal"}, {0x0101, "cinema", "Cinema HDR"}, {0x0102, "gaming", "Gaming HDR"},
    {0x0103, "console", "Console HDR"}, {0x0104, "hdr400", "DisplayHDR 400 True Black"},
    {0x0108, "hdr500", "DisplayHDR 500 True Black"}, {0x0205, "dolby-bright", "Dolby Vision Bright"},
    {0x0206, "dolby-dark", "Dolby Vision Dark"}, {0x0207, "dolby-gaming", "Dolby Vision Gaming"},
    {0x0208, "dolby-software", "Dolby Vision Software"},
};
static const Choice LANGUAGES[] = {
    {1, "zh-tw", "Chinese (traditional)"}, {2, "en", "English"}, {3, "fr", "French"}, {4, "de", "German"},
    {5, "it", "Italian"}, {6, "ja", "Japanese"}, {7, "ko", "Korean"}, {8, "pt-pt", "Portuguese (Portugal)"},
    {9, "ru", "Russian"}, {10, "es", "Spanish"}, {11, "sv", "Swedish"}, {12, "tr", "Turkish"},
    {13, "zh-cn", "Chinese (simplified)"}, {14, "pt-br", "Portuguese (Brazil)"}, {15, "ar", "Arabic"},
    {16, "bg", "Bulgarian"}, {17, "hr", "Croatian"}, {18, "cs", "Czech"}, {19, "da", "Danish"}, {20, "nl", "Dutch"},
    {21, "et", "Estonian"}, {22, "fi", "Finnish"}, {23, "el", "Greek"}, {24, "he", "Hebrew"}, {25, "hi", "Hindi"},
    {26, "hu", "Hungarian"}, {27, "lv", "Latvian"}, {28, "lt", "Lithuanian"}, {29, "no", "Norwegian"},
    {30, "pl", "Polish"}, {31, "ro", "Romanian"}, {32, "sr", "Serbian"}, {33, "sk", "Slovak"},
    {34, "sl", "Slovenian"}, {35, "th", "Thai"}, {36, "uk", "Ukrainian"}, {37, "vi", "Vietnamese"},
    {38, "fa", "Persian"}, {39, "id", "Indonesian"},
};
static const Choice INPUTS[] = {
    {0x01, "vga1", "VGA 1"}, {0x02, "vga2", "VGA 2"}, {0x03, "dvi1", "DVI 1"}, {0x04, "dvi2", "DVI 2"},
    {0x05, "comp1", "Composite 1"}, {0x06, "comp2", "Composite 2"}, {0x07, "svideo1", "S-Video 1"},
    {0x08, "svideo2", "S-Video 2"}, {0x09, "tuner1", "Tuner 1"}, {0x0A, "tuner2", "Tuner 2"},
    {0x0B, "tuner3", "Tuner 3"}, {0x0C, "comp-video1", "Component 1"}, {0x0D, "comp-video2", "Component 2"},
    {0x0E, "comp-video3", "Component 3"}, {0x0F, "dp1", "DisplayPort 1"}, {0x10, "dp2", "DisplayPort 2"},
    {0x11, "hdmi1", "HDMI 1"}, {0x12, "hdmi2", "HDMI 2"}, {0x13, "hdmi3", "HDMI 3"}, {0x14, "hdmi4", "HDMI 4"},
    {0x15, "tb1", "Thunderbolt 1"}, {0x16, "tb2", "Thunderbolt 2"}, {0x17, "tb3", "Thunderbolt 3"},
    {0x18, "tb4", "Thunderbolt 4"}, {0x1A, "usbc1", "USB-C 1"}, {0x1B, "usbc2", "USB-C 2"},
    {0x1C, "usbc3", "USB-C 3"}, {0x1D, "usbc4", "USB-C 4"}, {0x1E, "sdi1", "SDI 1"}, {0x1F, "sdi2", "SDI 2"},
};
static const Choice GAMEVISUAL[] = {
    {1, "cinema", "Cinema"}, {2, "scenery", "Scenery"}, {3, "srgb", "sRGB"}, {4, "user", "User"},
    {5, "racing", "Racing"}, {6, "rts", "RTS/RPG"}, {7, "fps", "FPS"}, {8, "moba", "MOBA"},
    {9, "night-vision", "Night Vision"}, {10, "srgb-cal", "sRGB Cal"},
};
static const Choice PORTABLE_SPLENDID[] = {
    {1, "theater", "Theater"}, {2, "scenery", "Scenery"}, {3, "srgb", "sRGB"}, {4, "standard", "Standard"},
    {5, "game", "Game"}, {6, "night", "Night View"}, {7, "reading", "Reading"}, {8, "darkroom", "Darkroom"},
    {9, "user", "User"},
};
static const Choice SPLENDID_MODES[] = {
    {1, "theater", "Theater"}, {2, "scenery", "Scenery"}, {3, "srgb", "sRGB"}, {4, "standard", "Standard"},
    {5, "game", "Game"}, {6, "night", "Night View"}, {7, "reading", "Reading"}, {8, "darkroom", "Darkroom"},
    {9, "night-vision", "Night Vision"},
};
static const Choice GAMING_SHORTCUTS[] = {
    {0, "none", "None"}, {1, "gameplus", "GamePlus"}, {2, "gamevisual", "GameVisual"},
    {3, "brightness", "Brightness"}, {4, "mute", "Mute"}, {5, "shadow-boost", "Shadow Boost"},
    {6, "contrast", "Contrast"}, {7, "input", "Input"}, {8, "hdr", "HDR"}, {9, "blue-light", "Blue Light Filter"},
    {10, "color-temp", "Color Temp"}, {11, "volume", "Volume"}, {12, "kvm", "KVM"}, {13, "smart-kvm", "Smart KVM"},
    {14, "frame-boost", "Frame-rate Boost"}, {15, "pixel-cleaning", "Pixel Cleaning"},
    {16, "custom1", "Customized Settings 1"}, {17, "custom2", "Customized Settings 2"},
};
static const Choice PROART_SHORTCUTS[] = {
    {0, "none", "None"}, {1, "user1", "User Mode 1"}, {2, "user2", "User Mode 2"}, {3, "brightness", "Brightness"},
    {4, "power-saving", "Power Saving"}, {5, "motion-sync", "Motion Sync"}, {6, "contrast", "Contrast"},
    {7, "input", "Input"}, {8, "hdr", "HDR"}, {9, "blue-light", "Blue Light Filter"},
    {10, "color-temp", "Color Temp"}, {11, "volume", "Volume"}, {12, "preset", "Preset"}, {14, "pip", "PIP"},
    {15, "user3", "User Mode 3"},
};
static const Choice MAINSTREAM_SHORTCUTS[] = {
    {0, "none", "None"}, {1, "quickfit", "QuickFit"}, {2, "splendid", "Splendid"}, {3, "brightness", "Brightness"},
    {4, "power-saving", "Power Saving"}, {5, "rest-reminder", "Rest Reminder"}, {6, "contrast", "Contrast"},
    {7, "input", "Input"}, {9, "blue-light", "Blue Light Filter"}, {10, "color-temp", "Color Temp"},
    {11, "volume", "Volume"}, {12, "color-aug", "Color Augmentation"},
};
static const Choice PORTABLE_SHORTCUTS[] = {
    {0, "none", "None"}, {1, "auto-rotate", "Auto Rotation"}, {2, "splendid", "Splendid"},
    {3, "brightness", "Brightness"}, {5, "display-settings", "Display Settings"}, {6, "contrast", "Contrast"},
    {7, "input", "Input"}, {9, "blue-light", "Blue Light Filter"}, {10, "color-temp", "Color Temp"},
    {11, "volume", "Volume"},
};
static const Choice CROSSHAIRS[] = {
    {0, "off", "Off"}, {1, "red-dot", "Red Dot"}, {2, "green-dot", "Green Dot"},
    {3, "red-bullseye", "Red Bullseye"}, {4, "green-bullseye", "Green Bullseye"},
    {5, "red-rangefinder", "Red Rangefinder"}, {6, "green-rangefinder", "Green Rangefinder"},
    {7, "blue-dot", "Blue Dot"}, {8, "green-dot-2", "Green Dot (2)"}, {9, "blue-mini-duplex", "Blue Mini Duplex"},
    {10, "green-mini-duplex", "Green Mini Duplex"}, {11, "blue-heavy-duplex", "Blue Heavy Duplex"},
    {12, "green-heavy-duplex", "Green Heavy Duplex"},
};
static const Choice TIMERS[] = {
    {0, "off", "Off"}, {1, "30", "30 min"}, {2, "40", "40 min"}, {3, "50", "50 min"}, {4, "60", "60 min"},
    {5, "90", "90 min"},
};
static const Choice DIMMING_LEVELS[] = {
    {0, "off", "Off"}, {1, "level1", "Level 1"}, {2, "level2", "Level 2"}, {3, "level3", "Level 3"},
    {4, "level4", "Level 4"}, {5, "level5", "Level 5"},
};
static const Choice SHADOW_BOOSTS[] = {
    {0, "off", "Off"}, {1, "level1", "Level 1"}, {2, "level2", "Level 2"}, {3, "level3", "Level 3"},
    {4, "dynamic", "Dynamic Adjustment"},
};
static const Choice GAMEPLUS_POSITIONS[] = {
    {1, "up", "Up"}, {2, "down", "Down"}, {3, "right", "Right"}, {4, "left", "Left"},
};
static const Choice FPS_COUNTERS[] = {{0, "off", "Off"}, {1, "number", "Number"}, {2, "graph", "Bar Graph"}};

// Pressing the keys of the on-screen menu from here.
static const Choice MENU_KEYS[] = {
    {MENU_OPEN, "show", "Show"}, {MENU_CLOSE, "close", "Close"}, {MENU_UP, "up", "Up"}, {MENU_DOWN, "down", "Down"},
    {MENU_LEFT, "left", "Left"}, {MENU_RIGHT, "right", "Right"}, {MENU_ENTER, "enter", "Enter"},
    {MENU_BACK, "back", "Back"}, {MENU_INPUT, "input", "Input"}, {MENU_QUICKFIT, "quickfit", "QuickFit"},
    {MENU_SHORTCUT_1, "shortcut1", "Shortcut 1"}, {MENU_SHORTCUT_2, "shortcut2", "Shortcut 2"},
    {MENU_CALIBRATE, "self-calibration", "Self Calibration"},
};
static const Choice REST_REMINDERS[] = {
    {0, "off", "Off"}, {1, "5min", "5 min"}, {2, "10min", "10 min"}, {3, "15min", "15 min"}, {4, "20min", "20 min"},
    {5, "25min", "25 min"}, {6, "30min", "30 min"}, {7, "35min", "35 min"}, {8, "40min", "40 min"},
    {9, "45min", "45 min"}, {10, "50min", "50 min"}, {11, "55min", "55 min"}, {12, "60min", "60 min"},
};
static const Choice PROXIMITY_DISTANCES[] = {
    {0x00, "off", "Off"}, {0x01, "120cm", "Up to 120 cm"}, {0x02, "90cm", "Up to 90 cm"},
    {0x03, "60cm", "Up to 60 cm"}, {0xFF, "tailored", "Tailored"},
};
static const Choice PROXIMITY_TIMERS[] = {{5, "5min", "5 minutes"}, {10, "10min", "10 minutes"}, {15, "15min", "15 minutes"}};
static const Choice KVMS[] = {
    {KVM_SMART, "smart", "Smart KVM"}, {KVM_USB_B, "usb-b", "USB-B Upstream"}, {KVM_USB_C, "usb-c", "USB-C Upstream"},
    {KVM_AUTO, "auto", "Auto KVM"},
};
static const Choice PIP_LAYOUTS[] = {
    {0, "off", "Off"}, {1, "pip-tr", "PIP top-right"}, {2, "pip-tl", "PIP top-left"},
    {3, "pip-br", "PIP bottom-right"}, {4, "pip-bl", "PIP bottom-left"}, {5, "pbp", "PBP 50/50"},
    {6, "pbp-wide-a", "PBP wide A"}, {7, "pbp-wide-b", "PBP wide B"},
};
static const Choice CLEANING_REMINDERS[] = {
    {0, "off", "Off"}, {2, "2h", "Every 2 hours"}, {4, "4h", "Every 4 hours"}, {8, "8h", "Every 8 hours"},
};
static const Choice SCREEN_MOVES[] = {
    {0, "off", "Off"}, {1, "light", "Light"}, {2, "middle", "Middle"}, {3, "strong", "Strong"},
};
static const Choice GAMING_POWER_SAVING[] = {{0, "standard", "Standard"}, {1, "power-saving", "Power Saving"}};
static const Choice POWER_SAVING[] = {{0, "normal", "Normal Level"}, {1, "deep", "Deep Level"}};
static const Choice INPUT_RANGES[] = {
    {0, "auto", "Auto"}, {1, "full", "Full"}, {2, "limited-235", "Limited 16-235"},
    {3, "limited-254", "Limited 16-254"}, {4, "sdi-full", "SDI Full"},
};
static const Choice BACKLIGHTS[] = {{0, "normal", "Normal"}, {1, "deep", "Deep"}};
static const Choice SIDE_VIEWS[] = {{0, "off", "Off"}, {1, "right", "Right Side"}, {2, "left", "Left Side"}};
static const Choice MODES_3D[] = {
    {0, "off", "Off"}, {1, "half-sbs", "Half SBS"}, {2, "full-sbs", "Full SBS"}, {3, "instant-3d", "Instant 3D"},
};
static const Choice EFFECTS_3D[] = {
    {0, "off", "Off"}, {1, "soft", "Soft"}, {2, "natural", "Natural"}, {3, "enhanced", "Enhanced"},
    {4, "extreme", "Extreme"},
};
static const Choice ASPECT_RATIOS[] = {
    {1, "1-1", "1:1"}, {3, "4-3", "4:3"}, {4, "5-4", "5:4"}, {5, "16-9", "16:9"}, {7, "21-9", "21:9"},
    {8, "32-9", "32:9"}, {21, "9-16", "9:16"}, {25, "16-18", "16:18"},
};

// The DisplayWidget layout.
static const Choice DW_GAMEVISUAL[] = {
    {0x03, "cinema", "Cinema"}, {0x0B, "scenery", "Scenery"}, {0x0D, "srgb", "sRGB"}, {0x0E, "user", "User"},
    {0x11, "racing", "Racing"}, {0x12, "rts", "RTS/RPG"}, {0x13, "fps", "FPS"}, {0x14, "moba", "MOBA"},
    {0x23, "night-vision", "Night Vision"},
};
static const Choice DW_CROSSHAIRS[] = {
    {0, "off", "Off"}, {6, "green-target", "Green Target Point"}, {5, "red-target", "Red Target Point"},
    {7, "cyan-target", "Cyan Target Point"}, {2, "green-dial", "Green Dial"}, {1, "red-dial", "Red Dial"},
    {3, "red-crosshair", "Red Crosshair"}, {4, "green-crosshair", "Green Crosshair"},
    {8, "green-cross-1", "Green Cross 1"}, {9, "cyan-cross-1", "Cyan Cross 1"},
    {10, "green-cross-2", "Green Cross 2"}, {11, "cyan-cross-2", "Cyan Cross 2"},
};
static const Choice DW_TIMERS[] = {
    {0, "off", "Off"}, {30, "30", "30 min"}, {40, "40", "40 min"}, {50, "50", "50 min"}, {60, "60", "60 min"},
    {90, "90", "90 min"},
};
static const Choice DW_SHADOW_BOOSTS[] = {
    {0, "off", "Off"}, {1, "level1", "Level 1"}, {2, "level2", "Level 2"}, {3, "level3", "Level 3"},
    {0xFF, "dynamic", "Dynamic Adjustment"},
};

// ---- rows

#define ROW(what, who, name, text, vcp, ...) \
    {.id = SETTING_##name, .kind = what, .models = who, .label = text, .code = vcp, __VA_ARGS__}
#define PICK_FROM(list) .choices = list, .choice_count = COUNT(list)

// Which bits of the code: all of them, or a byte that has the code to itself, or bits next to those
// of other settings.
#define WHOLE .mask = 0xFFFF
#define LOW_BYTE .mask = 0x00FF
#define HIGH_BYTE .mask = 0xFF00
#define SHARED(bits) .mask = bits, .flags = SHARES_CODE

#define NOTE(text) .note = text
#define NEED(...) .need = {__VA_ARGS__}
#define AVOID(...) .avoid = {__VA_ARGS__}
#define HDR_NOTE NOTE("Only applies while the monitor receives an HDR signal.")
// Monitors with the Neo Proximity Sensor list these under 0xED. On older ones it is Rest Reminder.
#define PROXIMITY_VALUES 0x0500, 0x0A00, 0x0F00
#define PROXIMITY_NOTE \
    NOTE("Neo Proximity Sensor: the screen goes black when you're away for the screen-off time.")
#define ELMB_NOTE                                                                              \
    NOTE("Extreme Low Motion Blur. Requires a supported fixed refresh rate (e.g. 120 Hz on "   \
         "OLEDs) and HDR off; turning it on switches Adaptive-Sync off.")

enum { GAMING_OR_DOCK = GAMING | DOCK, NO_GAMING = ALL_MODELS & ~GAMING_OR_DOCK };
enum { SPLENDID = MAINSTREAM | UNKNOWN_LINE | SHORT_DOCK, SPLENDID_OR_PROART = SPLENDID | PROART };

// The standard codes.
static const Setting ALL_LAYOUTS[] = {
    ROW(SLIDER, ALL_MODELS, BRIGHTNESS, "Brightness", VCP_BRIGHTNESS, WHOLE),
    ROW(SLIDER, ALL_MODELS, CONTRAST, "Contrast", VCP_CONTRAST, WHOLE),
    ROW(CHOICE, PROART, COLOR_TEMP, "Color Temperature", VCP_COLOR_TEMP, LOW_BYTE, PICK_FROM(PROART_TEMPERATURES)),
    ROW(CHOICE, NAMES_WARMTH, COLOR_TEMP, "Color Temperature", VCP_COLOR_TEMP, LOW_BYTE, PICK_FROM(WARMTHS)),
    ROW(CHOICE, NAMES_KELVIN, COLOR_TEMP, "Color Temperature", VCP_COLOR_TEMP, LOW_BYTE, PICK_FROM(TEMPERATURES)),
    ROW(SLIDER, ALL_MODELS, SHARPNESS, "Sharpness", VCP_SHARPNESS, WHOLE),
    ROW(SLIDER, ALL_MODELS, SATURATION, "Saturation", VCP_SATURATION, WHOLE),
    ROW(SLIDER, ALL_MODELS, HUE, "Hue", VCP_HUE, WHOLE),
    ROW(CHOICE, PROART, BACKLIGHT, "Backlight", VCP_BACKLIGHT, WHOLE, PICK_FROM(BACKLIGHTS)),
    ROW(SLIDER, ALL_MODELS, RED, "Red Gain", VCP_RED_GAIN, WHOLE),
    ROW(SLIDER, ALL_MODELS, GREEN, "Green Gain", VCP_GREEN_GAIN, WHOLE),
    ROW(SLIDER, ALL_MODELS, BLUE, "Blue Gain", VCP_BLUE_GAIN, WHOLE),
    ROW(SLIDER, ALL_MODELS, SAT_RED, "Saturation: Red", VCP_SAT_RED, WHOLE),
    ROW(SLIDER, ALL_MODELS, SAT_YELLOW, "Saturation: Yellow", VCP_SAT_YELLOW, WHOLE),
    ROW(SLIDER, ALL_MODELS, SAT_GREEN, "Saturation: Green", VCP_SAT_GREEN, WHOLE),
    ROW(SLIDER, ALL_MODELS, SAT_CYAN, "Saturation: Cyan", VCP_SAT_CYAN, WHOLE),
    ROW(SLIDER, ALL_MODELS, SAT_BLUE, "Saturation: Blue", VCP_SAT_BLUE, WHOLE),
    ROW(SLIDER, ALL_MODELS, SAT_MAGENTA, "Saturation: Magenta", VCP_SAT_MAGENTA, WHOLE),
    ROW(SLIDER, PROART, OFFSET_RED, "Red Offset", VCP_RED_OFFSET, WHOLE),
    ROW(SLIDER, PROART, OFFSET_GREEN, "Green Offset", VCP_GREEN_OFFSET, WHOLE),
    ROW(SLIDER, PROART, OFFSET_BLUE, "Blue Offset", VCP_BLUE_OFFSET, WHOLE),
    ROW(SLIDER, ANY_DOCK, ELECTROCHROMIC, "Electrochromic Dimming", VCP_ELECTROCHROMIC, WHOLE),
    ROW(SLIDER, ANY_DOCK, SCREEN_SIZE, "Virtual Screen Size", VCP_SCREEN_SIZE, WHOLE),
    ROW(SLIDER, ANY_DOCK, SCREEN_DISTANCE, "Screen Distance", VCP_SCREEN_DISTANCE, WHOLE),
    ROW(SLIDER, ANY_DOCK, LEVEL_ROLL, "Screen Leveling Roll", VCP_LEVEL_ROLL, WHOLE),
    ROW(SLIDER, ANY_DOCK, LEVEL_YAW, "Screen Leveling Yaw", VCP_LEVEL_YAW, WHOLE),
    ROW(SLIDER, ANY_DOCK, LEVEL_PITCH, "Screen Leveling Pitch", VCP_LEVEL_PITCH, WHOLE),
    ROW(SLIDER, ANY_DOCK, TEXT_OPTIMIZATION, "Text Optimization", VCP_TEXT_OPTIMIZATION, WHOLE),
    ROW(CHOICE, ANY_DOCK, SIDE_VIEW, "Side View", VCP_SIDE_VIEW, WHOLE, PICK_FROM(SIDE_VIEWS)),
    ROW(CHOICE, ANY_DOCK, MODE_3D, "3D Mode", VCP_3D_MODE, WHOLE, PICK_FROM(MODES_3D)),
    ROW(CHOICE, ANY_DOCK, EFFECT_3D, "3D Effect", VCP_3D_EFFECT, WHOLE, PICK_FROM(EFFECTS_3D)),
    ROW(CHOICE, ANY_DOCK, ASPECT_RATIO, "Aspect Ratio", VCP_ASPECT_RATIO, WHOLE, PICK_FROM(ASPECT_RATIOS)),
    ROW(SLIDER, ALL_MODELS, VOLUME, "Volume", VCP_VOLUME, WHOLE),
    ROW(CHOICE, ALL_MODELS, INPUT, "Input Source", VCP_INPUT, LOW_BYTE, PICK_FROM(INPUTS)),
    ROW(INFO, ALL_MODELS, ORIENTATION, "Orientation", VCP_ORIENTATION, WHOLE),
    ROW(CHOICE, ALL_MODELS, LANGUAGE, "OSD Language", VCP_OSD_LANGUAGE, LOW_BYTE, PICK_FROM(LANGUAGES)),
    ROW(CHOICE, ALL_MODELS, POWER, "Power", VCP_POWER, WHOLE, PICK_FROM(POWER_STATES), .flags = ASKS_FIRST,
        NOTE("The monitor may stop answering until you press its power button.")),
    ROW(INFO, ALL_MODELS, BATTERY, "Battery (%)", VCP_BATTERY, WHOLE),
    ROW(SLIDER, PORTABLE, PD_IN, "USB-C Power In", VCP_PD_IN, WHOLE),
    ROW(INFO, ALL_MODELS & ~PORTABLE, PD_IN, "USB-C Power In", VCP_PD_IN, WHOLE),
    ROW(SLIDER, PORTABLE, PD_OUT, "USB-C Power Out", VCP_PD_OUT, WHOLE),
    ROW(INFO, ALL_MODELS & ~PORTABLE, PD_OUT, "USB-C Power Out", VCP_PD_OUT, WHOLE),
    ROW(CHOICE, ALL_MODELS, MUTE, "Mute", VCP_MUTE, WHOLE, PICK_FROM(MUTED)),
    ROW(INFO, ALL_MODELS, USAGE_TIME, "Usage Time", VCP_USAGE_TIME, WHOLE),
    ROW(INFO, NOT_DOCK, MCU_FIRMWARE, "MCU Firmware", VCP_MCU_FIRMWARE, WHOLE),
    ROW(INFO, ALL_MODELS, FIRMWARE, "Firmware", VCP_FIRMWARE, WHOLE),
};

// The private codes on which the new and the legacy layout agree. Gamma is a standard code, but the
// DisplayWidget layout keeps it in the other byte.
static const Setting NEW_AND_LEGACY[] = {
    ROW(CHOICE, ALL_MODELS, GAMMA, "Gamma", VCP_GAMMA, HIGH_BYTE, PICK_FROM(GAMMAS)),
    ROW(CHOICE, PROART, MODE, "Preset", VCP_PROART_PRESET, WHOLE, PICK_FROM(PROART_PRESETS)),
    ROW(CHOICE, DOCK, MODE, "GameVisual", VCP_MODE, LOW_BYTE, PICK_FROM(GAMEVISUAL)),
    ROW(CHOICE, PORTABLE, MODE, "Splendid", VCP_MODE, LOW_BYTE, PICK_FROM(PORTABLE_SPLENDID)),
    ROW(CHOICE, SPLENDID, MODE, "Splendid", VCP_MODE, LOW_BYTE, PICK_FROM(SPLENDID_MODES)),
    ROW(CHOICE, PROART, DYNAMIC_DIMMING, "Dynamic Dimming", VCP_DYNAMIC_DIMMING, WHOLE, PICK_FROM(DIMMING_LEVELS)),
    ROW(CHOICE, NOT_PROART, SHADOW_BOOST, "Shadow Boost", VCP_SHADOW_BOOST, WHOLE, PICK_FROM(SHADOW_BOOSTS)),
    ROW(SLIDER, ALL_MODELS, BLUE_LIGHT, "Blue Light Filter", VCP_BLUE_LIGHT, WHOLE),
    ROW(SLIDER, PROART, SIGNAL, "Black Level Signal", VCP_BLACK_SIGNAL, WHOLE),
    ROW(CHOICE, PROART, INPUT_RANGE, "Input Range", VCP_INPUT_RANGE, WHOLE, PICK_FROM(INPUT_RANGES)),
    ROW(SLIDER, ALL_MODELS, OVERDRIVE, "Variable OD", VCP_OVERDRIVE, WHOLE, .flags = NOT_ON_OLED),
    ROW(CHOICE, NOT_PROART, CROSSHAIR, "Crosshair", VCP_CROSSHAIR, WHOLE, PICK_FROM(CROSSHAIRS)),
    ROW(CHOICE, NOT_PROART, TIMER, "Timer", VCP_TIMER, WHOLE, PICK_FROM(TIMERS)),
    ROW(CHOICE, NOT_PROART, DISPLAY_ALIGNMENT, "Display Alignment", VCP_DISPLAY_ALIGNMENT, WHOLE, PICK_FROM(OFF_ON)),
    ROW(ACTION, NOT_PROART, GAMEPLUS_POSITION, "GamePlus Position", VCP_GAMEPLUS_POSITION, WHOLE,
        PICK_FROM(GAMEPLUS_POSITIONS), AVOID(0xFE)),
    ROW(CHOICE, NOT_PROART, FPS_COUNTER, "FPS Counter", VCP_FPS_COUNTER, WHOLE, PICK_FROM(FPS_COUNTERS)),
    ROW(CHOICE, ALL_MODELS, PROXIMITY_DISTANCE, "Proximity Sensor Distance", VCP_PROXIMITY, SHARED(0x00FF),
        PICK_FROM(PROXIMITY_DISTANCES), NEED(PROXIMITY_VALUES), PROXIMITY_NOTE),
    ROW(CHOICE, ALL_MODELS, PROXIMITY_TIMER, "Proximity Screen-off Time", VCP_PROXIMITY, SHARED(0xFF00),
        PICK_FROM(PROXIMITY_TIMERS), NEED(PROXIMITY_VALUES), NOTE("Used while a detection distance is set.")),
    ROW(ACTION, ALL_MODELS, RESET, "Reset Mode", VCP_RESET_MODE, WHOLE, PICK_FROM(RESETS), .flags = ASKS_FIRST,
        NOTE("Resets every setting of the current picture mode to factory defaults.")),
    ROW(CHOICE, ALL_MODELS, REST_REMINDER, "Rest Reminder", VCP_REST_REMINDER, WHOLE, PICK_FROM(REST_REMINDERS), AVOID(PROXIMITY_VALUES)),
    ROW(CHOICE, ALL_MODELS, KVM, "KVM", VCP_KVM, WHOLE, PICK_FROM(KVMS), NEED(1, 2, 3, 4)),
    ROW(CHOICE, ALL_MODELS, PIP_LAYOUT, "PIP/PBP Layout", VCP_PIP_LAYOUT, WHOLE, PICK_FROM(PIP_LAYOUTS)),
    ROW(CHOICE, ALL_MODELS, PIP_SOURCE_A, "PIP Window A Source", VCP_PIP_SOURCES, SHARED(0x00FF), PICK_FROM(INPUTS)),
    ROW(CHOICE, ALL_MODELS, PIP_SOURCE_B, "PIP Window B Source", VCP_PIP_SOURCES, SHARED(0xFF00), PICK_FROM(INPUTS)),
    ROW(CHOICE, GAMING_OR_DOCK, PIP_MODE_A, "PIP Window A Mode", VCP_PIP_MODES, SHARED(0x00FF), PICK_FROM(GAMEVISUAL)),
    ROW(CHOICE, GAMING_OR_DOCK, PIP_MODE_B, "PIP Window B Mode", VCP_PIP_MODES, SHARED(0xFF00), PICK_FROM(GAMEVISUAL)),
    ROW(CHOICE, PORTABLE, PIP_MODE_A, "PIP Window A Mode", VCP_PIP_MODES, SHARED(0x00FF), PICK_FROM(PORTABLE_SPLENDID)),
    ROW(CHOICE, PORTABLE, PIP_MODE_B, "PIP Window B Mode", VCP_PIP_MODES, SHARED(0xFF00), PICK_FROM(PORTABLE_SPLENDID)),
    ROW(CHOICE, SPLENDID_OR_PROART, PIP_MODE_A, "PIP Window A Mode", VCP_PIP_MODES, SHARED(0x00FF), PICK_FROM(SPLENDID_MODES)),
    ROW(CHOICE, SPLENDID_OR_PROART, PIP_MODE_B, "PIP Window B Mode", VCP_PIP_MODES, SHARED(0xFF00), PICK_FROM(SPLENDID_MODES)),
    // Only a ProArt has the last of these keys, for its calibration.
    ROW(ACTION, PROART, OSD_KEYS, "OSD Keys", VCP_OSD_KEYS, WHOLE, PICK_FROM(MENU_KEYS)),
    ROW(ACTION, NOT_PROART, OSD_KEYS, "OSD Keys", VCP_OSD_KEYS, WHOLE, .choices = MENU_KEYS, .choice_count = COUNT(MENU_KEYS) - 1),
    ROW(CHOICE, GAMING_OR_DOCK | UNKNOWN_LINE | SHORT_DOCK, OSD_SHORTCUT_1, "OSD Shortcut 1", VCP_OSD_SHORTCUTS, SHARED(0xFF00), PICK_FROM(GAMING_SHORTCUTS)),
    ROW(CHOICE, GAMING_OR_DOCK | UNKNOWN_LINE | SHORT_DOCK, OSD_SHORTCUT_2, "OSD Shortcut 2", VCP_OSD_SHORTCUTS, SHARED(0x00FF), PICK_FROM(GAMING_SHORTCUTS)),
    ROW(CHOICE, PROART, OSD_SHORTCUT_1, "OSD Shortcut 1", VCP_OSD_SHORTCUTS, SHARED(0xFF00), PICK_FROM(PROART_SHORTCUTS)),
    ROW(CHOICE, PROART, OSD_SHORTCUT_2, "OSD Shortcut 2", VCP_OSD_SHORTCUTS, SHARED(0x00FF), PICK_FROM(PROART_SHORTCUTS)),
    ROW(CHOICE, MAINSTREAM, OSD_SHORTCUT_1, "OSD Shortcut 1", VCP_OSD_SHORTCUTS, SHARED(0xFF00), PICK_FROM(MAINSTREAM_SHORTCUTS)),
    ROW(CHOICE, MAINSTREAM, OSD_SHORTCUT_2, "OSD Shortcut 2", VCP_OSD_SHORTCUTS, SHARED(0x00FF), PICK_FROM(MAINSTREAM_SHORTCUTS)),
    ROW(CHOICE, PORTABLE, OSD_SHORTCUT_1, "OSD Shortcut 1", VCP_OSD_SHORTCUTS, SHARED(0xFF00), PICK_FROM(PORTABLE_SHORTCUTS)),
    ROW(CHOICE, PORTABLE, OSD_SHORTCUT_2, "OSD Shortcut 2", VCP_OSD_SHORTCUTS, SHARED(0x00FF), PICK_FROM(PORTABLE_SHORTCUTS)),
    ROW(INFO, ALL_MODELS, TABLE_VERSION, "ASUS VCP Table", VCP_VERSION, WHOLE),
};

static const Setting ONLY_NEW[] = {
    ROW(CHOICE, GAMING, MODE, "GameVisual", VCP_MODE, SHARED(0x00FF), PICK_FROM(GAMEVISUAL)),
    ROW(CHOICE, GAMING, COLOR_SPACE, "Display Color Space", VCP_MODE, SHARED(0xFF00), PICK_FROM(COLOR_SPACES), NEED(0x0100, 0x0200)),
    ROW(CHOICE, ALL_MODELS, HDR, "HDR Mode", VCP_HDR, WHOLE, PICK_FROM(HDR_MODES), HDR_NOTE),
    ROW(CHOICE, GAMING, ELMB, "ELMB", VCP_ELMB, WHOLE, PICK_FROM(OFF_ON), AVOID(0x1E), ELMB_NOTE),
    ROW(CHOICE, ALL_MODELS, CLEANING_REMINDER, "Pixel Cleaning Reminder", VCP_CLEANING_REMINDER, WHOLE, PICK_FROM(CLEANING_REMINDERS)),
    ROW(CHOICE, ALL_MODELS, SCREEN_MOVE, "Screen Move", VCP_SCREEN_MOVE, WHOLE, PICK_FROM(SCREEN_MOVES)),
    ROW(CHOICE, GAMING_OR_DOCK, POWER_SAVING, "Power Saving", VCP_POWER_SAVING, WHOLE, PICK_FROM(GAMING_POWER_SAVING)),
    ROW(CHOICE, NO_GAMING, POWER_SAVING, "Power Saving", VCP_POWER_SAVING, WHOLE, PICK_FROM(POWER_SAVING)),
    ROW(SLIDER, GAMING, OSD_TIMEOUT, "OSD Timeout (seconds)", VCP_OSD_LOOK, SHARED(0x00FF), AVOID(0x01)),
    ROW(SLIDER, GAMING, OSD_TRANSPARENCY, "OSD Transparency", VCP_OSD_LOOK, SHARED(0xFF00), AVOID(0x01)),

    ROW(SWITCH, PROART, HDR_PREVIEW, "HDR Preview", VCP_SWITCHES, SHARED(0x0001)),
    ROW(SWITCH, NOT_PROART, VRR, "Adaptive-Sync / VRR", VCP_SWITCHES, SHARED(0x0001)),
    ROW(SWITCH, ALL_MODELS, ASCR, "ASCR", VCP_SWITCHES, .mask = 0x0002, .flags = SHARES_CODE | NOT_ON_OLED),
    ROW(SWITCH, GAMING, SNIPER, "Sniper", VCP_SWITCHES, SHARED(0x0004)),
    ROW(SWITCH, PROART, PRESET_LOCK, "Preset Lock", VCP_SWITCHES, SHARED(0x0004)),
    ROW(SWITCH, ALL_MODELS, SCREEN_SAVER, "Screen Dimming", VCP_SWITCHES, SHARED(0x0008)),
    ROW(SWITCH, ALL_MODELS, PIXEL_CLEANING, "Pixel Cleaning", VCP_SWITCHES, .mask = PIXEL_CLEANING_BIT, .flags = SHARES_CODE | ASKS_FIRST,
        NOTE("Starts the 6 minute pixel cleaning cycle. The screen goes dark.")),
    ROW(SWITCH, NOT_DOCK, LOGO_DETECTION, "Logo Detection", VCP_SWITCHES, SHARED(0x0020)),
    ROW(SWITCH, ANY_DOCK, AUTO_TRANSPARENCY, "Auto Transparency", VCP_SWITCHES, SHARED(0x0020)),
    ROW(SWITCH, NOT_DOCK, UNIFORM_BRIGHTNESS, "Uniform Brightness", VCP_SWITCHES, SHARED(0x0040)),
    ROW(SWITCH, ANY_DOCK, OVERCLOCKING, "Overclocking", VCP_SWITCHES, SHARED(0x0040)),
    ROW(SWITCH, ANY_DOCK, STABILIZER, "Spatial Stabilizer", VCP_SWITCHES, SHARED(0x0080)),
    ROW(SWITCH, GAMING | PROART, UNIFORMITY_COMPENSATION, "Uniformity Compensation", VCP_SWITCHES, SHARED(0x0100)),
    ROW(SWITCH, ANY_DOCK, SPATIAL_LOCK, "Spatial Lock", VCP_SWITCHES, SHARED(0x0400)),
    ROW(SWITCH, NOT_DOCK, TASKBAR_DETECTION, "Taskbar Detection", VCP_SWITCHES, SHARED(0x0800)),
    ROW(SWITCH, ANY_DOCK, FRAME_BOOST, "Frame-rate Boost", VCP_SWITCHES, SHARED(0x0800)),
    ROW(SWITCH, ALL_MODELS, BOUNDARY_DETECTION, "Boundary Detection", VCP_SWITCHES, SHARED(0x1000)),
    ROW(SWITCH, ALL_MODELS, OUTER_DIMMING, "Outer Dimming Control", VCP_SWITCHES, SHARED(0x2000)),
    ROW(SWITCH, ALL_MODELS, GLOBAL_DIMMING, "Global Dimming Control", VCP_SWITCHES, SHARED(0x4000)),

    // Seen on an XG27AQDMES with firmware 103.
    ROW(SWITCH, GAMING, POWER_INDICATOR, "Power Indicator", VCP_SYSTEM_SWITCHES, SHARED(0x0001)),
    ROW(SWITCH, GAMING, POWER_KEY_LOCK, "Power Key Lock", VCP_SYSTEM_SWITCHES, SHARED(0x0002),
        NOTE("Stops the power button from turning the monitor off.")),
    ROW(SWITCH, GAMING, KEY_LOCK, "Key Lock", VCP_SYSTEM_SWITCHES, SHARED(0x0004),
        NOTE("Locks the monitor's joystick and buttons. Turn it off here, or with the monitor's buttons.")),
    ROW(SWITCH, GAMING, AUTO_INPUT, "Auto Input Detection", VCP_SYSTEM_SWITCHES, SHARED(0x0010)),
};

static const Setting ONLY_LEGACY[] = {
    ROW(CHOICE, GAMING, MODE, "GameVisual", VCP_MODE, LOW_BYTE, PICK_FROM(GAMEVISUAL)),
    ROW(CHOICE, ALL_MODELS, ASCR, "ASCR", VCP_LEGACY_ASCR, WHOLE, PICK_FROM(OFF_ON), .flags = NOT_ON_OLED,
        .listed_after = SETTING_HUE),
    ROW(CHOICE, ALL_MODELS, HDR, "HDR Mode", VCP_LEGACY_HDR, WHOLE, PICK_FROM(HDR_MODES), HDR_NOTE),
    ROW(CHOICE, GAMING_OR_DOCK, POWER_SAVING, "Power Saving", VCP_LEGACY_POWER_SAVING, WHOLE, PICK_FROM(GAMING_POWER_SAVING)),
    ROW(CHOICE, NO_GAMING, POWER_SAVING, "Power Saving", VCP_LEGACY_POWER_SAVING, WHOLE, PICK_FROM(POWER_SAVING)),
};

// From DisplayWidget 4.0.0.461. docs/PROTOCOL.md has the codes that are not here.
static const Setting ONLY_DISPLAYWIDGET[] = {
    ROW(CHOICE, ALL_MODELS, MODE, "GameVisual", VCP_MODE, LOW_BYTE, PICK_FROM(DW_GAMEVISUAL)),
    ROW(CHOICE, ALL_MODELS, GAMMA, "Gamma", VCP_GAMMA, LOW_BYTE, PICK_FROM(GAMMAS), .listed_after = SETTING_HUE),
    ROW(SLIDER, ALL_MODELS, BLUE_LIGHT, "Blue Light Filter", VCP_DW_BLUE_LIGHT, WHOLE, .listed_after = SETTING_HUE),
    ROW(CHOICE, ALL_MODELS, SHADOW_BOOST, "Shadow Boost", VCP_DW_SHADOW_BOOST, WHOLE, PICK_FROM(DW_SHADOW_BOOSTS), NEED(3)),
    ROW(CHOICE, ALL_MODELS, ASCR, "ASCR", VCP_DW_ASCR, WHOLE, PICK_FROM(OFF_ON)),
    ROW(SLIDER, ALL_MODELS, OVERDRIVE, "Variable OD", VCP_DW_OVERDRIVE, WHOLE),
    ROW(CHOICE, ALL_MODELS, CROSSHAIR, "Crosshair", VCP_DW_CROSSHAIR, WHOLE, PICK_FROM(DW_CROSSHAIRS), NEED(6)),
    ROW(SLIDER, ALL_MODELS, CROSSHAIR_X, "Crosshair Position (Left / Right)", VCP_DW_CROSSHAIR_X, WHOLE),
    ROW(SLIDER, ALL_MODELS, CROSSHAIR_Y, "Crosshair Position (Up / Down)", VCP_DW_CROSSHAIR_Y, WHOLE),
    ROW(CHOICE, ALL_MODELS, TIMER, "Timer", VCP_DW_TIMER, WHOLE, PICK_FROM(DW_TIMERS), NEED(30)),
    ROW(CHOICE, ALL_MODELS, FPS_COUNTER, "FPS Counter", VCP_DW_FPS_COUNTER, WHOLE, PICK_FROM(FPS_COUNTERS), NEED(2)),
    ROW(SLIDER, ALL_MODELS, TIMER_X, "Timer / FPS Position (Left / Right)", VCP_DW_TIMER_X, WHOLE),
    ROW(SLIDER, ALL_MODELS, TIMER_Y, "Timer / FPS Position (Up / Down)", VCP_DW_TIMER_Y, WHOLE),
};
// clang-format on

// ---- looking up

static const struct {
    const Setting *rows;
    size_t count;
    bool in[LAYOUT_DISPLAYWIDGET + 1];
} TABLES[] = {
    {ALL_LAYOUTS, COUNT(ALL_LAYOUTS), {false, true, true, true}},
    {NEW_AND_LEGACY, COUNT(NEW_AND_LEGACY), {false, true, true, false}},
    {ONLY_NEW, COUNT(ONLY_NEW), {false, true, false, false}},
    {ONLY_LEGACY, COUNT(ONLY_LEGACY), {false, false, true, false}},
    {ONLY_DISPLAYWIDGET, COUNT(ONLY_DISPLAYWIDGET), {false, false, false, true}},
};

void catalog_settings(const Model *model, Layout layout, const Setting *out[SETTING_COUNT]) {
    memset(out, 0, SETTING_COUNT * sizeof *out);
    for (size_t t = 0; t < COUNT(TABLES); t++) {
        if (!TABLES[t].in[layout]) continue;
        for (size_t i = 0; i < TABLES[t].count; i++) {
            const Setting *row = &TABLES[t].rows[i];
            if (row->models & model->traits) out[row->id] = row;
        }
    }
}
