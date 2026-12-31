#include "catalog.h"
#include "base/text.h"
#include <stdio.h>
#include <string.h>

// ---- models

const char *bare_model(const char *model) {
    while (is_space((u8)*model))
        model++;
    const char *rest = str_startsi(model, "ASUS ")  ? model + 5
                       : str_startsi(model, "ROG ") ? model + 4
                                                    : model;
    while (is_space((u8)*rest))
        rest++;
    return *rest ? rest : model;
}
bool model_is(const char *model, const char *name) {
    model = bare_model(model);
    return str_startsi(model, name) && is_blank(model + strlen(name));
}
static size_t trimmed_len(const char *s) {
    size_t n = strlen(s);
    while (n && is_space((u8)s[n - 1]))
        n--;
    return n;
}
// The two letters that open every model name; 0 when there is no name.
#define PREFIX(a, b) ((a) << 8 | (b))
static int model_prefix(const char *model) {
    model = bare_model(model);
    return trimmed_len(model) >= 2 ? PREFIX(to_lower((u8)model[0]), to_lower((u8)model[1])) : 0;
}

ProductLine product_line(const char *model) {
    if (trimmed_len(bare_model(model)) < 5) return LINE_UNKNOWN;
    if (is_dock(model)) return LINE_GAMING;
    switch (model_prefix(model)) {
    case PREFIX('v', 'g'):
    case PREFIX('p', 'g'):
    case PREFIX('x', 'g'): return LINE_GAMING;
    case PREFIX('v', 'x'):
    case PREFIX('v', 'p'):
    case PREFIX('v', 'y'):
    case PREFIX('v', 'z'):
    case PREFIX('v', 'u'):
    case PREFIX('v', 'a'):
    case PREFIX('v', 't'):
    case PREFIX('b', 'e'): return LINE_MAINSTREAM;
    case PREFIX('m', 'b'):
    case PREFIX('m', 'q'): return LINE_PORTABLE;
    case PREFIX('p', 'a'):
    case PREFIX('p', 'q'): return LINE_PROART;
    default: return LINE_UNKNOWN;
    }
}
const char *product_line_name(ProductLine line) {
    static const char *const names[] = {"Gaming", "MainStream", "Portable", "ProArt", "Unknown"};
    return names[line];
}
bool is_dock(const char *model) {
    return str_findi(model, "_d") != NULL;
}
bool is_oled(const char *model) {
    model = bare_model(model);
    if (str_findi(model, "mq")) return true;
    int prefix = model_prefix(model), seventh = trimmed_len(model) > 6 ? to_lower((u8)model[6]) : 0;
    return (prefix == PREFIX('v', 'g') || prefix == PREFIX('p', 'g') || prefix == PREFIX('x', 'g'))
           && (seventh == 'd' || seventh == 'w');
}
bool is_self_calibrating(const char *model) {
    static const char *const names[] = {"pa32dc", "pa24us", "pa32ucxr", "pa32uce", "pa27ucge"};
    for (size_t i = 0; i < COUNT(names); i++)
        if (model_is(model, names[i])) return true;
    return false;
}
bool usage_time_in_minutes(const char *model) {
    return model_is(model, "pa32qcv");
}
void format_usage_time(u16 raw, bool minutes, char out[24]) {
    int h = raw / 60, m = raw % 60;
    if (!minutes)
        snprintf(out, 24, raw == 1 ? "%d hour" : "%d hours", raw);
    else if (!h)
        snprintf(out, 24, "%d min", m);
    else if (!m)
        snprintf(out, 24, h == 1 ? "%d hour" : "%d hours", h);
    else
        snprintf(out, 24, "%dh %dm", h, m);
}
bool is_asus_vendor(u16 id) {
    static const u8 ranges[][2] = {{0x1A, 0x1A}, {0x55, 0x58}, {0x66, 0x69}, {0x77, 0x7A},
                                   {0x88, 0x8B}, {0x99, 0x9C}, {0xA0, 0xA3}, {0xB1, 0xB4},
                                   {0xC2, 0xC5}, {0xD3, 0xD6}, {0xE4, 0xE7}, {0xF5, 0xF8}};
    for (size_t i = 0; i < COUNT(ranges); i++)
        if (id >= ranges[i][0] && id <= ranges[i][1]) return true;
    return false;
}

// ---- choices

// Two settings can share one 16-bit code, one byte each. The same list then exists with its values
// in the low and in the high byte.
// clang-format off
#define LOW_BYTE(raw, name, label) {raw, name, label},
#define HIGH_BYTE(raw, name, label) {(raw) << 8, name, label},
#define PACKED_CHOICES(list) static const Choice list##_LO[] = {list##_LIST(LOW_BYTE)}, list##_HI[] = {list##_LIST(HIGH_BYTE)};

static const Choice OFF_ON[] = {{0, "off", "Off"}, {1, "on", "On"}};

// MCCS audio mute: 1 is muted, 2 is not.
static const Choice MUTE[] = {{2, "off", "Off"}, {1, "on", "On"}};
static const Choice POWER_CHOICES[] = {{1, "on", "On"}, {4, "standby", "Standby"}, {5, "off", "Off"}};
static const Choice RESET_CHOICES[] = {{1, "reset", "Reset to defaults"}};

// High byte of 0xDC on new-layout gaming monitors; the low byte is the GameVisual mode (probed on an XG27AQDMES).
static const Choice COLOR_SPACES[] = {{0x0000, "wide-gamut", "Wide Gamut"}, {0x0100, "srgb", "sRGB"}, {0x0200, "dci-p3", "DCI-P3"}};
static const Choice GAMMA_CHOICES[] = {
    {0x5000, "1.8", "1.8"}, {0x6400, "2.0", "2.0"}, {0x7800, "2.2", "2.2"}, {0x8C00, "2.4", "2.4"}, {0x9600, "2.5", "2.5"}, {0xA000, "2.6", "2.6"},
};
static const Choice CT_PROART[] = {
    {0x04, "5000k", "5000K"}, {0x0E, "5500k", "5500K"}, {0x05, "6500k", "6500K"}, {0x06, "7500k", "7500K"}, {0x08, "9300k", "9300K"},
    {0x10, "12000k", "12000K"}, {0x0F, "p3-theater", "P3-Theater"}, {0x11, "m-model", "M Model"},
};
static const Choice CT_WARM[] = {{0x05, "warm", "Warm"}, {0x06, "normal", "Normal"}, {0x08, "cool", "Cool"}, {0x0B, "user", "User"}};
static const Choice CT_GAMING[] = {
    {0x03, "4000k", "4000K"}, {0x04, "5000k", "5000K"}, {0x05, "6500k", "6500K"}, {0x06, "7500k", "7500K"}, {0x07, "8200k", "8200K"},
    {0x08, "9300k", "9300K"}, {0x09, "10000k", "10000K"}, {0x0B, "user", "User"}, {0x0E, "5500k", "5500K"}, {0x0F, "6000k", "6000K"},
    {0x10, "7000k", "7000K"}, {0x11, "8000k", "8000K"},
};
static const Choice PROART_PRESETS[] = {
    {0x01FF, "native", "Native"}, {0x05FF, "srgb", "sRGB"}, {0x08FF, "adobe-rgb", "Adobe RGB"}, {0x09FF, "bt2020", "BT.2020"},
    {0x0AFF, "dci-p3", "DCI-P3"}, {0x0BFF, "dicom", "DICOM"}, {0x0EFF, "rec709", "Rec.709"}, {0x16FF, "user1", "User 1"}, {0x17FF, "user2", "User 2"},
    {0x1EFF, "user3", "User 3"}, {0x1FFF, "display-p3", "Display P3"}, {0x20FF, "m-model-p3", "M Model P3"}, {0x18FF, "dicom-0", "DICOM 0 cd/m²"},
    {0x19FF, "dicom-100", "DICOM 100 cd/m²"}, {0x1AFF, "dicom-300", "DICOM 300 cd/m²"}, {0x1BFF, "dicom-500", "DICOM 500 cd/m²"},
    {0x1CFF, "dicom-50", "DICOM 50 cd/m²"}, {0x1DFF, "dicom-auto", "DICOM Auto"}, {0x0F00, "hdr-pq-dci", "HDR PQ DCI Optimized"},
    {0x0F01, "hdr-pq-dci-clip", "HDR PQ DCI Clip"}, {0x0F02, "hdr-pq-dci-basic", "HDR PQ DCI Basic"},
    {0x1000, "hdr-pq-bt2020", "HDR PQ BT.2020 Optimized"}, {0x1001, "hdr-pq-bt2020-clip", "HDR PQ BT.2020 Clip"},
    {0x1002, "hdr-pq-bt2020-basic", "HDR PQ BT.2020 Basic"}, {0x1400, "hdr-pq", "HDR PQ Optimized"}, {0x1401, "hdr-pq-clip", "HDR PQ Clip"},
    {0x1402, "hdr-pq-basic", "HDR PQ Basic"}, {0x1303, "dolby-dark", "Dolby Vision Dark"}, {0x1304, "dolby-bright", "Dolby Vision Bright"},
    {0x11FF, "hdr-hlg-bt2100", "HDR HLG BT.2100"}, {0x12FF, "hdr-hlg-dci", "HDR HLG DCI"},
};
static const Choice HDR_MODES[] = {
    {0x0000, "off", "Off / no HDR signal"}, {0x0101, "cinema", "Cinema HDR"}, {0x0102, "gaming", "Gaming HDR"}, {0x0103, "console", "Console HDR"},
    {0x0104, "hdr400", "DisplayHDR 400 True Black"}, {0x0108, "hdr500", "DisplayHDR 500 True Black"}, {0x0205, "dolby-bright", "Dolby Vision Bright"},
    {0x0206, "dolby-dark", "Dolby Vision Dark"}, {0x0207, "dolby-gaming", "Dolby Vision Gaming"}, {0x0208, "dolby-software", "Dolby Vision Software"},
};
static const Choice LANGUAGES[] = {
    {1, "zh-tw", "Chinese (traditional)"}, {2, "en", "English"}, {3, "fr", "French"}, {4, "de", "German"}, {5, "it", "Italian"},
    {6, "ja", "Japanese"}, {7, "ko", "Korean"}, {8, "pt-pt", "Portuguese (Portugal)"}, {9, "ru", "Russian"}, {10, "es", "Spanish"},
    {11, "sv", "Swedish"}, {12, "tr", "Turkish"}, {13, "zh-cn", "Chinese (simplified)"}, {14, "pt-br", "Portuguese (Brazil)"}, {15, "ar", "Arabic"},
    {16, "bg", "Bulgarian"}, {17, "hr", "Croatian"}, {18, "cs", "Czech"}, {19, "da", "Danish"}, {20, "nl", "Dutch"}, {21, "et", "Estonian"},
    {22, "fi", "Finnish"}, {23, "el", "Greek"}, {24, "he", "Hebrew"}, {25, "hi", "Hindi"}, {26, "hu", "Hungarian"}, {27, "lv", "Latvian"},
    {28, "lt", "Lithuanian"}, {29, "no", "Norwegian"}, {30, "pl", "Polish"}, {31, "ro", "Romanian"}, {32, "sr", "Serbian"}, {33, "sk", "Slovak"},
    {34, "sl", "Slovenian"}, {35, "th", "Thai"}, {36, "uk", "Ukrainian"}, {37, "vi", "Vietnamese"}, {38, "fa", "Persian"}, {39, "id", "Indonesian"},
};

#define INPUTS_LIST(X) \
    X(0x01, "vga1", "VGA 1") X(0x02, "vga2", "VGA 2") X(0x03, "dvi1", "DVI 1") X(0x04, "dvi2", "DVI 2") X(0x05, "comp1", "Composite 1") \
    X(0x06, "comp2", "Composite 2") X(0x07, "svideo1", "S-Video 1") X(0x08, "svideo2", "S-Video 2") X(0x09, "tuner1", "Tuner 1") \
    X(0x0A, "tuner2", "Tuner 2") X(0x0B, "tuner3", "Tuner 3") X(0x0C, "comp-video1", "Component 1") X(0x0D, "comp-video2", "Component 2") \
    X(0x0E, "comp-video3", "Component 3") X(0x0F, "dp1", "DisplayPort 1") X(0x10, "dp2", "DisplayPort 2") X(0x11, "hdmi1", "HDMI 1") \
    X(0x12, "hdmi2", "HDMI 2") X(0x13, "hdmi3", "HDMI 3") X(0x14, "hdmi4", "HDMI 4") X(0x15, "tb1", "Thunderbolt 1") X(0x16, "tb2", "Thunderbolt 2") \
    X(0x17, "tb3", "Thunderbolt 3") X(0x18, "tb4", "Thunderbolt 4") X(0x1A, "usbc1", "USB-C 1") X(0x1B, "usbc2", "USB-C 2") \
    X(0x1C, "usbc3", "USB-C 3") X(0x1D, "usbc4", "USB-C 4") X(0x1E, "sdi1", "SDI 1") X(0x1F, "sdi2", "SDI 2")
PACKED_CHOICES(INPUTS)

#define GAMING_MODES_LIST(X) \
    X(1, "cinema", "Cinema") X(2, "scenery", "Scenery") X(3, "srgb", "sRGB") X(4, "user", "User") X(5, "racing", "Racing") X(6, "rts", "RTS/RPG") \
    X(7, "fps", "FPS") X(8, "moba", "MOBA") X(9, "night-vision", "Night Vision") X(10, "srgb-cal", "sRGB Cal")
PACKED_CHOICES(GAMING_MODES)

#define PORTABLE_MODES_LIST(X) \
    X(1, "theater", "Theater") X(2, "scenery", "Scenery") X(3, "srgb", "sRGB") X(4, "standard", "Standard") X(5, "game", "Game") \
    X(6, "night", "Night View") X(7, "reading", "Reading") X(8, "darkroom", "Darkroom") X(9, "user", "User")
PACKED_CHOICES(PORTABLE_MODES)

#define SPLENDID_MODES_LIST(X) \
    X(1, "theater", "Theater") X(2, "scenery", "Scenery") X(3, "srgb", "sRGB") X(4, "standard", "Standard") X(5, "game", "Game") \
    X(6, "night", "Night View") X(7, "reading", "Reading") X(8, "darkroom", "Darkroom") X(9, "night-vision", "Night Vision")
PACKED_CHOICES(SPLENDID_MODES)

#define SHORTCUTS_GAMING_LIST(X) \
    X(0, "none", "None") X(1, "gameplus", "GamePlus") X(2, "gamevisual", "GameVisual") X(3, "brightness", "Brightness") X(4, "mute", "Mute") \
    X(5, "shadow-boost", "Shadow Boost") X(6, "contrast", "Contrast") X(7, "input", "Input") X(8, "hdr", "HDR") \
    X(9, "blue-light", "Blue Light Filter") X(10, "color-temp", "Color Temp") X(11, "volume", "Volume") X(12, "kvm", "KVM") \
    X(13, "smart-kvm", "Smart KVM") X(14, "frame-boost", "Frame-rate Boost") X(15, "pixel-cleaning", "Pixel Cleaning") \
    X(16, "custom1", "Customized Settings 1") X(17, "custom2", "Customized Settings 2")
PACKED_CHOICES(SHORTCUTS_GAMING)

#define SHORTCUTS_PROART_LIST(X) \
    X(0, "none", "None") X(1, "user1", "User Mode 1") X(2, "user2", "User Mode 2") X(3, "brightness", "Brightness") \
    X(4, "power-saving", "Power Saving") X(5, "motion-sync", "Motion Sync") X(6, "contrast", "Contrast") X(7, "input", "Input") X(8, "hdr", "HDR") \
    X(9, "blue-light", "Blue Light Filter") X(10, "color-temp", "Color Temp") X(11, "volume", "Volume") X(12, "preset", "Preset") X(14, "pip", "PIP") \
    X(15, "user3", "User Mode 3")
PACKED_CHOICES(SHORTCUTS_PROART)

#define SHORTCUTS_MAINSTREAM_LIST(X) \
    X(0, "none", "None") X(1, "quickfit", "QuickFit") X(2, "splendid", "Splendid") X(3, "brightness", "Brightness") \
    X(4, "power-saving", "Power Saving") X(5, "rest-reminder", "Rest Reminder") X(6, "contrast", "Contrast") X(7, "input", "Input") \
    X(9, "blue-light", "Blue Light Filter") X(10, "color-temp", "Color Temp") X(11, "volume", "Volume") X(12, "color-aug", "Color Augmentation")
PACKED_CHOICES(SHORTCUTS_MAINSTREAM)

#define SHORTCUTS_PORTABLE_LIST(X) \
    X(0, "none", "None") X(1, "auto-rotate", "Auto Rotation") X(2, "splendid", "Splendid") X(3, "brightness", "Brightness") \
    X(5, "display-settings", "Display Settings") X(6, "contrast", "Contrast") X(7, "input", "Input") X(9, "blue-light", "Blue Light Filter") \
    X(10, "color-temp", "Color Temp") X(11, "volume", "Volume")
PACKED_CHOICES(SHORTCUTS_PORTABLE)
static const Choice CROSSHAIRS[] = {
    {0, "off", "Off"}, {1, "red-dot", "Red Dot"}, {2, "green-dot", "Green Dot"}, {3, "red-bullseye", "Red Bullseye"},
    {4, "green-bullseye", "Green Bullseye"}, {5, "red-rangefinder", "Red Rangefinder"}, {6, "green-rangefinder", "Green Rangefinder"},
    {7, "blue-dot", "Blue Dot"}, {8, "green-dot-2", "Green Dot (2)"}, {9, "blue-mini-duplex", "Blue Mini Duplex"},
    {10, "green-mini-duplex", "Green Mini Duplex"}, {11, "blue-heavy-duplex", "Blue Heavy Duplex"}, {12, "green-heavy-duplex", "Green Heavy Duplex"},
};
static const Choice TIMER[] = {
    {0, "off", "Off"}, {1, "30", "30 min"}, {2, "40", "40 min"}, {3, "50", "50 min"}, {4, "60", "60 min"}, {5, "90", "90 min"},
};
static const Choice DYNAMIC_DIMMING[] = {
    {0, "off", "Off"}, {1, "level1", "Level 1"}, {2, "level2", "Level 2"}, {3, "level3", "Level 3"}, {4, "level4", "Level 4"},
    {5, "level5", "Level 5"},
};
static const Choice SHADOW_BOOST[] = {
    {0, "off", "Off"}, {1, "level1", "Level 1"}, {2, "level2", "Level 2"}, {3, "level3", "Level 3"}, {4, "dynamic", "Dynamic Adjustment"},
};
static const Choice GAMEPLUS_POS[] = {{1, "up", "Up"}, {2, "down", "Down"}, {3, "right", "Right"}, {4, "left", "Left"}};
static const Choice FPS_COUNTER[] = {{0, "off", "Off"}, {1, "number", "Number"}, {2, "graph", "Bar Graph"}};

#define OSD_KEYS_LIST(X) \
    X(1, "show", "Show") X(0, "close", "Close") X(2, "up", "Up") X(3, "down", "Down") \
    X(5, "left", "Left") X(4, "right", "Right") X(6, "enter", "Enter") X(7, "back", "Back") \
    X(8, "input", "Input") X(9, "quickfit", "QuickFit") X(10, "shortcut1", "Shortcut 1") X(11, "shortcut2", "Shortcut 2")
static const Choice OSD_KEYS[] = {OSD_KEYS_LIST(LOW_BYTE)}, OSD_KEYS_PROART[] = {OSD_KEYS_LIST(LOW_BYTE) {12, "self-calibration", "Self Calibration"},};
static const Choice REST_REMINDER[] = {
    {0, "off", "Off"}, {1, "5min", "5 min"}, {2, "10min", "10 min"}, {3, "15min", "15 min"}, {4, "20min", "20 min"}, {5, "25min", "25 min"},
    {6, "30min", "30 min"}, {7, "35min", "35 min"}, {8, "40min", "40 min"}, {9, "45min", "45 min"}, {10, "50min", "50 min"}, {11, "55min", "55 min"},
    {12, "60min", "60 min"},
};

// Neo Proximity Sensor, packed into 0xED: low byte distance, high byte minutes until the screen turns off.
static const Choice PROXIMITY_DISTANCE[] = {
    {0x00, "off", "Off"}, {0x01, "120cm", "Up to 120 cm"}, {0x02, "90cm", "Up to 90 cm"}, {0x03, "60cm", "Up to 60 cm"},
    {0xFF, "tailored", "Tailored"},
};
static const Choice PROXIMITY_TIMER[] = {{0x0500, "5min", "5 minutes"}, {0x0A00, "10min", "10 minutes"}, {0x0F00, "15min", "15 minutes"}};
static const Choice KVM_CHOICES[] = {{1, "smart", "Smart KVM"}, {2, "usb-b", "USB-B Upstream"}, {3, "usb-c", "USB-C Upstream"}, {4, "auto", "Auto KVM"}};
static const Choice PIP_MODES[] = {
    {0, "off", "Off"}, {1, "pip-tr", "PIP top-right"}, {2, "pip-tl", "PIP top-left"}, {3, "pip-br", "PIP bottom-right"},
    {4, "pip-bl", "PIP bottom-left"}, {5, "pbp", "PBP 50/50"}, {6, "pbp-wide-a", "PBP wide A"}, {7, "pbp-wide-b", "PBP wide B"},
};
static const Choice OLED_REMINDER[] = {{0, "off", "Off"}, {2, "2h", "Every 2 hours"}, {4, "4h", "Every 4 hours"}, {8, "8h", "Every 8 hours"}};
static const Choice SCREEN_MOVE[] = {{0, "off", "Off"}, {1, "light", "Light"}, {2, "middle", "Middle"}, {3, "strong", "Strong"}};
static const Choice POWER_SAVING_GAMING[] = {{0, "standard", "Standard"}, {1, "power-saving", "Power Saving"}};
static const Choice POWER_SAVING_OTHER[] = {{0, "normal", "Normal Level"}, {1, "deep", "Deep Level"}};
static const Choice INPUT_RANGE[] = {
    {0, "auto", "Auto"}, {1, "full", "Full"}, {2, "limited-235", "Limited 16-235"}, {3, "limited-254", "Limited 16-254"}, {4, "sdi-full", "SDI Full"},
};
static const Choice BACKLIGHT[] = {{0, "normal", "Normal"}, {1, "deep", "Deep"}};
static const Choice AIRVISION_SIDE_VIEW[] = {{0, "off", "Off"}, {1, "right", "Right Side"}, {2, "left", "Left Side"}};
static const Choice AIRVISION_3D_MODE[] = {{0, "off", "Off"}, {1, "half-sbs", "Half SBS"}, {2, "full-sbs", "Full SBS"}, {3, "instant-3d", "Instant 3D"}};
static const Choice AIRVISION_3D_EFFECT[] = {
    {0, "off", "Off"}, {1, "soft", "Soft"}, {2, "natural", "Natural"}, {3, "enhanced", "Enhanced"}, {4, "extreme", "Extreme"},
};
static const Choice AIRVISION_ASPECT[] = {
    {1, "1-1", "1:1"}, {3, "4-3", "4:3"}, {4, "5-4", "5:4"}, {5, "16-9", "16:9"}, {7, "21-9", "21:9"}, {8, "32-9", "32:9"}, {21, "9-16", "9:16"},
    {25, "16-18", "16:18"},
};

// Old-layout monitors (XG27UQ).
static const Choice OLD_MODES[] = {
    {0x03, "cinema", "Cinema"}, {0x0B, "scenery", "Scenery"}, {0x0D, "srgb", "sRGB"}, {0x0E, "user", "User"}, {0x11, "racing", "Racing"},
    {0x12, "rts", "RTS/RPG"}, {0x13, "fps", "FPS"}, {0x14, "moba", "MOBA"}, {0x23, "night-vision", "Night Vision"},
};
static const Choice OLD_CROSSHAIRS[] = {
    {0, "off", "Off"}, {6, "green-target", "Green Target Point"}, {5, "red-target", "Red Target Point"}, {7, "cyan-target", "Cyan Target Point"},
    {2, "green-dial", "Green Dial"}, {1, "red-dial", "Red Dial"}, {3, "red-crosshair", "Red Crosshair"}, {4, "green-crosshair", "Green Crosshair"},
    {8, "green-cross-1", "Green Cross 1"}, {9, "cyan-cross-1", "Cyan Cross 1"}, {10, "green-cross-2", "Green Cross 2"},
    {11, "cyan-cross-2", "Cyan Cross 2"},
};
static const Choice OLD_TIMER[] = {
    {0, "off", "Off"}, {30, "30", "30 min"}, {40, "40", "40 min"}, {50, "50", "50 min"}, {60, "60", "60 min"}, {90, "90", "90 min"},
};
static const Choice OLD_SHADOW_BOOST[] = {
    {0, "off", "Off"}, {1, "level1", "Level 1"}, {2, "level2", "Level 2"}, {3, "level3", "Level 3"}, {0xFF, "dynamic", "Dynamic Adjustment"},
};
static const Choice OLD_GAMMA[] = {
    {0x50, "1.8", "1.8"}, {0x64, "2.0", "2.0"}, {0x78, "2.2", "2.2"}, {0x8C, "2.4", "2.4"}, {0x96, "2.5", "2.5"}, {0xA0, "2.6", "2.6"},
};

// ---- the table

// Which monitors a row applies to. A dock counts as a gaming monitor for its choices but has settings of its own.
// SHORT_DOCK is a dock whose name (R1_D) is too short to tell its product line: a dock's own settings, but the choices of an unknown monitor.
enum {
    GAMING = 1, DOCK = 2, MAINSTREAM = 4, PORTABLE = 8, PROART = 16, OTHER = 32, SHORT_DOCK = 64, ALL = 127,
    ANY_DOCK = DOCK | SHORT_DOCK, NOT_PROART = ALL & ~PROART, NOT_DOCK = ALL & ~ANY_DOCK,
};
// Choices that depend on the model.
enum { AS_LISTED, PICK_COLOR_TEMPS, PICK_MODES_LO, PICK_MODES_HI, PICK_SHORTCUTS_LO, PICK_SHORTCUTS_HI };

typedef struct { u8 on, pick; Feature f; } Row;

#define ROW(on, k, key, label, vcp, group, ...) {on, AS_LISTED, {key, label, group, .kind = k, .code = vcp, __VA_ARGS__}},
#define PICK(on, pick, key, label, vcp, group, ...) {on, pick, {key, label, group, .kind = KIND_ENUM, .code = vcp, __VA_ARGS__}},
#define SLIDER(on, ...) ROW(on, KIND_CONTINUOUS, __VA_ARGS__, .choices = NULL)
#define INFO(on, ...) ROW(on, KIND_INFO, __VA_ARGS__, .choices = NULL)
#define CHOOSE(on, ch, ...) ROW(on, KIND_ENUM, __VA_ARGS__, .choices = ch, .choice_count = COUNT(ch))
#define ACTION(on, ch, ...) ROW(on, KIND_ACTION, __VA_ARGS__, .choices = ch, .choice_count = COUNT(ch))
#define TOGGLE(on, key, label, b, group, ...) ROW(on, KIND_TOGGLE, key, label, VCP_TOGGLES, group, .bit = b, .table = TABLE_NEW, __VA_ARGS__)
#define SWITCH(key, label, b, ...) ROW(GAMING, KIND_TOGGLE, key, label, VCP_SYSTEM_SWITCHES, "System", .bit = b, .table = TABLE_NEW, __VA_ARGS__)
#define MASK(m) .mask = m
#define PACKED(m) .packed = true, .mask = m
#define NEED(...) .need = (const u16[]){__VA_ARGS__}, .need_count = sizeof((const u16[]){__VA_ARGS__}) / 2
#define AVOID(...) .avoid = (const u16[]){__VA_ARGS__}, .avoid_count = sizeof((const u16[]){__VA_ARGS__}) / 2
#define NOTE(text) .note = text
#define FORCED(text) .force = true, .note = text
#define NOT_ON_OLED .hide_oled = true
#define NEW_ONLY .table = TABLE_NEW
#define LEGACY_ONLY .table = TABLE_LEGACY

#define HDR_NOTE "Only applies while the monitor receives an HDR signal."
// Values that monitors with the Neo Proximity Sensor list under 0xED; on older models the code is the Rest Reminder.
#define PROXIMITY_VALUES 0x0500, 0x0A00, 0x0F00

static const Row ROWS[] = {
    SLIDER(ALL, "brightness", "Brightness", VCP_BRIGHTNESS, "Picture")
    SLIDER(ALL, "contrast", "Contrast", VCP_CONTRAST, "Picture")
    PICK(ALL, PICK_COLOR_TEMPS, "color-temp", "Color Temperature", VCP_COLOR_TEMP, "Picture", MASK(0x00FF))
    SLIDER(ALL, "red", "Red Gain", VCP_RED_GAIN, "Color")
    SLIDER(ALL, "green", "Green Gain", VCP_GREEN_GAIN, "Color")
    SLIDER(ALL, "blue", "Blue Gain", VCP_BLUE_GAIN, "Color")
    SLIDER(ALL, "sat-red", "Saturation: Red", VCP_SAT_RED, "Color")
    SLIDER(ALL, "sat-yellow", "Saturation: Yellow", VCP_SAT_YELLOW, "Color")
    SLIDER(ALL, "sat-green", "Saturation: Green", VCP_SAT_GREEN, "Color")
    SLIDER(ALL, "sat-cyan", "Saturation: Cyan", VCP_SAT_CYAN, "Color")
    SLIDER(ALL, "sat-blue", "Saturation: Blue", VCP_SAT_BLUE, "Color")
    SLIDER(ALL, "sat-magenta", "Saturation: Magenta", VCP_SAT_MAGENTA, "Color")
    SLIDER(ALL, "volume", "Volume", VCP_VOLUME, "System")
    CHOOSE(ALL, INPUTS_LO, "input", "Input Source", VCP_INPUT, "System", MASK(0x00FF))
    CHOOSE(ALL, GAMMA_CHOICES, "gamma", "Gamma", VCP_GAMMA, "Picture", MASK(0xFF00))
    SLIDER(ALL, "sharpness", "Sharpness", VCP_SHARPNESS, "Picture")
    SLIDER(ALL, "saturation", "Saturation", VCP_SATURATION, "Picture")
    SLIDER(ALL, "hue", "Hue", VCP_HUE, "Picture")
    INFO(ALL, "orientation", "Orientation", VCP_ORIENTATION, "System")
    INFO(ALL, "usage-hours", "Usage Time", VCP_USAGE_HOURS, "Info")
    CHOOSE(ALL, LANGUAGES, "language", "OSD Language", VCP_OSD_LANGUAGE, "System", MASK(0x00FF))
    CHOOSE(ALL, POWER_CHOICES, "power", "Power", VCP_POWER, "System", FORCED("The monitor may stop answering until you press its power button."))
    INFO(ALL, "battery", "Battery (%)", VCP_BATTERY, "System")
    SLIDER(PORTABLE, "pd-in", "USB-C Power In", VCP_PD_IN, "System")
    INFO(ALL & ~PORTABLE, "pd-in", "USB-C Power In", VCP_PD_IN, "System")
    SLIDER(PORTABLE, "pd-out", "USB-C Power Out", VCP_PD_OUT, "System")
    INFO(ALL & ~PORTABLE, "pd-out", "USB-C Power Out", VCP_PD_OUT, "System")

    // New-layout gaming monitors keep Display Color Space in the high byte of 0xDC, so a GameVisual change writes only the low one.
    CHOOSE(PROART, PROART_PRESETS, "mode", "Preset", VCP_PROART_PRESET, "Picture")
    CHOOSE(GAMING, GAMING_MODES_LO, "mode", "GameVisual", VCP_MODE, "Picture", PACKED(0x00FF), NEW_ONLY)
    CHOOSE(DOCK, GAMING_MODES_LO, "mode", "GameVisual", VCP_MODE, "Picture", MASK(0x00FF))
    PICK(MAINSTREAM | PORTABLE | OTHER | SHORT_DOCK, PICK_MODES_LO, "mode", "Splendid", VCP_MODE, "Picture", MASK(0x00FF))

    SLIDER(ALL, "od", "Variable OD", VCP_OVERDRIVE, "Gaming", NOT_ON_OLED)
    CHOOSE(GAMING | DOCK, POWER_SAVING_GAMING, "power-saving", "Power Saving", 0xE1, "System", NEW_ONLY)
    CHOOSE(ALL & ~(GAMING | DOCK), POWER_SAVING_OTHER, "power-saving", "Power Saving", 0xE1, "System", NEW_ONLY)
    CHOOSE(GAMING | DOCK, POWER_SAVING_GAMING, "power-saving", "Power Saving", 0xEE, "System", LEGACY_ONLY)
    CHOOSE(ALL & ~(GAMING | DOCK), POWER_SAVING_OTHER, "power-saving", "Power Saving", 0xEE, "System", LEGACY_ONLY)
    CHOOSE(ALL, OFF_ON, "ascr", "ASCR", 0xE1, "Picture", LEGACY_ONLY, NOT_ON_OLED)
    CHOOSE(ALL, HDR_MODES, "hdr", "HDR Mode", VCP_HDR, "HDR", NEW_ONLY, NOTE(HDR_NOTE))
    CHOOSE(ALL, HDR_MODES, "hdr", "HDR Mode", VCP_HDR_LEGACY, "HDR", LEGACY_ONLY, NOTE(HDR_NOTE))
    CHOOSE(NOT_PROART, CROSSHAIRS, "crosshair", "Crosshair", 0xE3, "GamePlus")
    CHOOSE(NOT_PROART, TIMER, "timer", "Timer", 0xE4, "GamePlus")
    CHOOSE(PROART, DYNAMIC_DIMMING, "dynamic-dimming", "Dynamic Dimming", 0xE5, "Picture")
    CHOOSE(NOT_PROART, SHADOW_BOOST, "shadow-boost", "Shadow Boost", 0xE5, "Picture")
    SLIDER(ALL, "blue-light", "Blue Light Filter", VCP_BLUE_LIGHT, "Picture")
    CHOOSE(NOT_PROART, OFF_ON, "display-alignment", "Display Alignment", 0xE7, "GamePlus")
    ACTION(NOT_PROART, GAMEPLUS_POS, "gameplus-position", "GamePlus Position", VCP_GAMEPLUS_POSITION, "GamePlus", AVOID(0xFE))
    CHOOSE(NOT_PROART, FPS_COUNTER, "fps-counter", "FPS Counter", 0xEA, "GamePlus")
    ACTION(PROART, OSD_KEYS_PROART, "osd", "OSD Keys", VCP_OSD_OPERATE, "OSD")
    ACTION(NOT_PROART, OSD_KEYS, "osd", "OSD Keys", VCP_OSD_OPERATE, "OSD")
    ACTION(ALL, RESET_CHOICES, "reset", "Reset Mode", VCP_RESET_MODE, "System", FORCED("Resets every setting of the current picture mode to factory defaults."))
    CHOOSE(ALL, REST_REMINDER, "rest-reminder", "Rest Reminder", 0xED, "System", AVOID(PROXIMITY_VALUES))
    CHOOSE(ALL, KVM_CHOICES, "kvm", "KVM", VCP_KVM, "System", NEED(1, 2, 3, 4))
    CHOOSE(ALL, PROXIMITY_DISTANCE, "proximity-distance", "Proximity Sensor Distance", 0xED, "OLED Care", PACKED(0x00FF), NEED(PROXIMITY_VALUES),
           NOTE("Neo Proximity Sensor: the screen goes black when you're away for the screen-off time."))
    CHOOSE(ALL, PROXIMITY_TIMER, "proximity-timer", "Proximity Screen-off Time", 0xED, "OLED Care", PACKED(0xFF00), NEED(PROXIMITY_VALUES),
           NOTE("Used while a detection distance is set."))
    CHOOSE(ALL, PIP_MODES, "pip-mode", "PIP/PBP Layout", 0xF4, "PIP")
    CHOOSE(ALL, INPUTS_LO, "pip-source-a", "PIP Window A Source", 0xF5, "PIP", PACKED(0x00FF))
    CHOOSE(ALL, INPUTS_HI, "pip-source-b", "PIP Window B Source", 0xF5, "PIP", PACKED(0xFF00))
    PICK(ALL, PICK_MODES_LO, "pip-mode-a", "PIP Window A Mode", 0xF6, "PIP", PACKED(0x00FF))
    PICK(ALL, PICK_MODES_HI, "pip-mode-b", "PIP Window B Mode", 0xF6, "PIP", PACKED(0xFF00))
    CHOOSE(ALL, OLED_REMINDER, "pixel-clean-reminder", "Pixel Cleaning Reminder", 0xF8, "OLED Care", NEW_ONLY)
    CHOOSE(ALL, SCREEN_MOVE, "screen-move", "Screen Move", 0xF9, "OLED Care", NEW_ONLY)
    PICK(ALL, PICK_SHORTCUTS_HI, "osd-shortcut-1", "OSD Shortcut 1", 0xFB, "OSD", PACKED(0xFF00))
    PICK(ALL, PICK_SHORTCUTS_LO, "osd-shortcut-2", "OSD Shortcut 2", 0xFB, "OSD", PACKED(0x00FF))
    TOGGLE(PROART, "hdr-preview", "HDR Preview", 0x0001, "HDR")
    TOGGLE(NOT_PROART, "vrr", "Adaptive-Sync / VRR", 0x0001, "Gaming")
    TOGGLE(ALL, "ascr", "ASCR", 0x0002, "Picture", NOT_ON_OLED)
    TOGGLE(GAMING, "sniper", "Sniper", 0x0004, "GamePlus")
    // On the legacy layout 0xDC holds the mode alone and is written whole.
    CHOOSE(GAMING, GAMING_MODES_LO, "mode", "GameVisual", VCP_MODE, "Picture", MASK(0x00FF), LEGACY_ONLY)
    CHOOSE(GAMING, COLOR_SPACES, "color-space", "Display Color Space", VCP_MODE, "Color", PACKED(0xFF00), NEW_ONLY, NEED(0x0100, 0x0200))
    CHOOSE(GAMING, OFF_ON, "elmb", "ELMB", 0xEE, "Gaming", NEW_ONLY, AVOID(0x1E),
           NOTE("Extreme Low Motion Blur. Requires a supported fixed refresh rate (e.g. 120 Hz on OLEDs) and HDR off; turning it on switches Adaptive-Sync off."))
    TOGGLE(PROART, "preset-lock", "Preset Lock", 0x0004, "Picture")
    TOGGLE(ALL, "screen-saver", "Screen Dimming", 0x0008, "OLED Care")
    TOGGLE(ALL, "pixel-cleaning", "Pixel Cleaning", 0x0010, "OLED Care", FORCED("Starts the 6 minute pixel cleaning cycle. The screen goes dark."))
    TOGGLE(NOT_DOCK, "auto-logo-brightness", "Logo Detection", 0x0020, "OLED Care")
    TOGGLE(NOT_DOCK, "uniform-brightness", "Uniform Brightness", 0x0040, "OLED Care")
    TOGGLE(GAMING | PROART, "uniformity-compensation", "Uniformity Compensation", 0x0100, "Picture")
    TOGGLE(NOT_DOCK, "taskbar-detection", "Taskbar Detection", 0x0800, "OLED Care")
    TOGGLE(ALL, "boundary-detection", "Boundary Detection", 0x1000, "OLED Care")
    TOGGLE(ALL, "outer-dimming", "Outer Dimming Control", 0x2000, "OLED Care")
    TOGGLE(ALL, "global-dimming", "Global Dimming Control", 0x4000, "OLED Care")
    CHOOSE(ALL, MUTE, "mute", "Mute", 0x8D, "System")
    // System Setup switches, one bit each in 0xFC, and the OSD bytes in 0xE9 (probed on an XG27AQDMES, firmware 103).
    SWITCH("power-indicator", "Power Indicator", 0x0001)
    SWITCH("power-key-lock", "Power Key Lock", 0x0002, NOTE("Stops the power button from turning the monitor off."))
    SWITCH("key-lock", "Key Lock", 0x0004, NOTE("Locks the monitor's joystick and buttons. Turn it off here, or with the monitor's buttons."))
    SWITCH("auto-input", "Auto Input Detection", 0x0010)
    SLIDER(GAMING, "osd-timeout", "OSD Timeout (seconds)", 0xE9, "OSD", PACKED(0x00FF), NEW_ONLY, AVOID(0x01))
    SLIDER(GAMING, "osd-transparency", "OSD Transparency", 0xE9, "OSD", PACKED(0xFF00), NEW_ONLY, AVOID(0x01))
    INFO(NOT_DOCK, "mcu-firmware", "MCU Firmware", VCP_MCU_FIRMWARE, "Info")
    INFO(ALL, "vcp-version", "ASUS VCP Table", VCP_VERSION, "Info")
    INFO(ALL, "firmware", "Firmware", VCP_FIRMWARE, "Info")

    CHOOSE(PROART, INPUT_RANGE, "input-range", "Input Range", 0xE4, "Color")
    CHOOSE(PROART, BACKLIGHT, "backlight", "Backlight", 0x6B, "Picture")
    SLIDER(PROART, "signal", "Black Level Signal", VCP_BLACK_SIGNAL, "Picture")
    SLIDER(PROART, "offset-red", "Red Offset", 0x6C, "Color")
    SLIDER(PROART, "offset-green", "Green Offset", 0x6E, "Color")
    SLIDER(PROART, "offset-blue", "Blue Offset", 0x70, "Color")

    SLIDER(ANY_DOCK, "electrochromic", "Electrochromic Dimming", 0x83, "Spatial")
    SLIDER(ANY_DOCK, "screen-size", "Virtual Screen Size", 0x7C, "Spatial")
    SLIDER(ANY_DOCK, "screen-distance", "Screen Distance", 0x7D, "Spatial")
    SLIDER(ANY_DOCK, "level-roll", "Screen Leveling Roll", 0x67, "Spatial")
    SLIDER(ANY_DOCK, "level-yaw", "Screen Leveling Yaw", 0x68, "Spatial")
    SLIDER(ANY_DOCK, "level-pitch", "Screen Leveling Pitch", 0x69, "Spatial")
    SLIDER(ANY_DOCK, "text-opt", "Text Optimization", 0x81, "Spatial")
    CHOOSE(ANY_DOCK, AIRVISION_SIDE_VIEW, "side-view", "Side View", VCP_MCU_FIRMWARE, "Spatial")
    CHOOSE(ANY_DOCK, AIRVISION_3D_MODE, "3d-mode", "3D Mode", 0x7A, "Spatial")
    CHOOSE(ANY_DOCK, AIRVISION_3D_EFFECT, "3d-effect", "3D Effect", 0x85, "Spatial")
    CHOOSE(ANY_DOCK, AIRVISION_ASPECT, "aspect-ratio", "Aspect Ratio", 0xD3, "Spatial")
    TOGGLE(ANY_DOCK, "spatial-auto-transparency", "Auto Transparency", 0x0020, "Spatial")
    TOGGLE(ANY_DOCK, "spatial-overclocking", "Overclocking", 0x0040, "Spatial")
    TOGGLE(ANY_DOCK, "spatial-stabilizer", "Spatial Stabilizer", 0x0080, "Spatial")
    TOGGLE(ANY_DOCK, "spatial-lock", "Spatial Lock", 0x0400, "Spatial")
    TOGGLE(ANY_DOCK, "spatial-frame-boost", "Frame-rate Boost", 0x0800, "Spatial")
};

// These replace every private code of the table above on old-layout monitors: there 0xEF is Shadow Boost, not the vendor byte, and
// 0xEC is the crosshair, not Reset Mode. Mapped from DisplayWidget 4.0.0.461; the codes left out are in docs/PROTOCOL.md.
static const Row OLD_ROWS[] = {
    CHOOSE(ALL, OLD_MODES, "mode", "GameVisual", VCP_MODE, "Picture", MASK(0x00FF))
    CHOOSE(ALL, OLD_GAMMA, "gamma", "Gamma", VCP_GAMMA, "Picture", MASK(0x00FF))
    SLIDER(ALL, "blue-light", "Blue Light Filter", VCP_OLD_BLUE_LIGHT, "Picture")
    CHOOSE(ALL, OLD_SHADOW_BOOST, "shadow-boost", "Shadow Boost", 0xEF, "Picture", NEED(3))
    CHOOSE(ALL, OFF_ON, "ascr", "ASCR", 0xE4, "Picture")
    SLIDER(ALL, "od", "Variable OD", 0xE2, "Gaming")
    CHOOSE(ALL, OLD_CROSSHAIRS, "crosshair", "Crosshair", VCP_OLD_CROSSHAIR, "GamePlus", NEED(6))
    SLIDER(ALL, "crosshair-x", "Crosshair Position (Left / Right)", VCP_OLD_CROSSHAIR_X, "GamePlus")
    SLIDER(ALL, "crosshair-y", "Crosshair Position (Up / Down)", VCP_OLD_CROSSHAIR_Y, "GamePlus")
    CHOOSE(ALL, OLD_TIMER, "timer", "Timer", VCP_OLD_TIMER, "GamePlus", NEED(0x1E))
    CHOOSE(ALL, FPS_COUNTER, "fps-counter", "FPS Counter", VCP_OLD_FPS_COUNTER, "GamePlus", NEED(2))
    SLIDER(ALL, "timer-x", "Timer / FPS Position (Left / Right)", VCP_OLD_TIMER_X, "GamePlus")
    SLIDER(ALL, "timer-y", "Timer / FPS Position (Up / Down)", VCP_OLD_TIMER_Y, "GamePlus")
};
// clang-format on

// ---- building

static void set_choices(Feature *f, const Choice *c, size_t n) {
    f->choices = c;
    f->choice_count = (u16)n;
}
#define SET(f, table) set_choices(f, table, COUNT(table))
#define SET_BYTE(f, high, list) set_choices(f, (high) ? list##_HI : list##_LO, COUNT(list##_LO))

static bool warm_color_temps(const char *model) {
    int p = model_prefix(model);
    return (p >> 8 == 'v' && p & 0xFF && strchr("xpyzuatg", p & 0xFF)) || p == PREFIX('b', 'e')
           || p == PREFIX('m', 'b');
}
static void pick_choices(Feature *f, int pick, const char *model, ProductLine line) {
    bool high = pick == PICK_MODES_HI || pick == PICK_SHORTCUTS_HI;
    switch (pick) {
    case PICK_COLOR_TEMPS:
        if (line == LINE_PROART)
            SET(f, CT_PROART);
        else if (warm_color_temps(model))
            SET(f, CT_WARM);
        else
            SET(f, CT_GAMING);
        break;
    case PICK_MODES_LO:
    case PICK_MODES_HI:
        if (line == LINE_GAMING)
            SET_BYTE(f, high, GAMING_MODES);
        else if (line == LINE_PORTABLE)
            SET_BYTE(f, high, PORTABLE_MODES);
        else
            SET_BYTE(f, high, SPLENDID_MODES);
        break;
    case PICK_SHORTCUTS_LO:
    case PICK_SHORTCUTS_HI:
        if (line == LINE_PROART)
            SET_BYTE(f, high, SHORTCUTS_PROART);
        else if (line == LINE_MAINSTREAM)
            SET_BYTE(f, high, SHORTCUTS_MAINSTREAM);
        else if (line == LINE_PORTABLE)
            SET_BYTE(f, high, SHORTCUTS_PORTABLE);
        else
            SET_BYTE(f, high, SHORTCUTS_GAMING);
        break;
    }
}

static size_t add_rows(const Row *rows, size_t count, const char *model, Table table,
                       Feature *out) {
    static const u8 by_line[] = {[LINE_GAMING] = GAMING,
                                 [LINE_MAINSTREAM] = MAINSTREAM,
                                 [LINE_PORTABLE] = PORTABLE,
                                 [LINE_PROART] = PROART,
                                 [LINE_UNKNOWN] = OTHER};
    ProductLine line = product_line(model);
    u8 here = !is_dock(model) ? by_line[line] : line == LINE_GAMING ? DOCK : SHORT_DOCK;
    Feature *f = out;
    for (const Row *r = rows; r < rows + count; r++) {
        if (!(r->on & here)
            || (table != TABLE_ANY && r->f.table != TABLE_ANY && r->f.table != table))
            continue;
        *f = r->f;
        if (!f->mask) f->mask = 0xFFFF;
        pick_choices(f, r->pick, model, line);
        f++;
    }
    return (size_t)(f - out);
}
size_t catalog_build(const char *model, Table table, Feature out[MAX_FEATURES]) {
    _Static_assert(COUNT(ROWS) <= MAX_FEATURES, "raise MAX_FEATURES");
    return add_rows(ROWS, COUNT(ROWS), model, table, out);
}
size_t catalog_build_old(const char *model, Feature out[MAX_FEATURES]) {
    size_t all = catalog_build(model, TABLE_LEGACY, out), n = 0;
    for (size_t i = 0; i < all; i++)
        if (!is_private_code(out[i].code) && out[i].code != VCP_GAMMA) out[n++] = out[i];
    return n + add_rows(OLD_ROWS, COUNT(OLD_ROWS), model, TABLE_ANY, out + n);
}

bool has_old_layout_modes(const u16 *modes, size_t n) {
    int seen = 0; // Racing, RTS/RPG and FPS: values the current layout never lists under 0xDC
    while (n--) {
        if (*modes >= 0x11 && *modes <= 0x13) seen |= 1 << (*modes - 0x11);
        modes++;
    }
    return seen == 7;
}
// With a Dial on, the XG27UQ reports a limit of 3722 x 2042, but its own menu reaches 3774 x 2094
// (issue #11, read with Red Dial). The limit of the Target Points is right; that of the Crosshairs
// has not been measured.
u16 old_crosshair_extra(const char *model, u16 crosshair) {
    return str_findi(model, "XG27UQ") && (crosshair == 1 || crosshair == 2) ? 52 : 0;
}

// ---- lookups

int group_rank(const char *group) {
    static const char *const order[] = {"Picture",  "Color",     "HDR",     "Gaming",
                                        "GamePlus", "OLED Care", "Spatial", "System",
                                        "PIP",      "OSD",       "Info"};
    int i = 0;
    while (i < (int)COUNT(order) && strcmp(group, order[i]))
        i++;
    return i;
}
const char *kind_name(Kind kind) {
    static const char *const names[] = {"continuous", "enum", "toggle", "action", "info"};
    return names[kind];
}
const Choice *feature_choice(const Feature *f, u16 value) {
    for (const Choice *c = f->choices, *end = c + f->choice_count; c < end; c++)
        if ((c->raw & f->mask) == (value & f->mask)) return c;
    if (f->code != VCP_PROART_PRESET || strcmp(f->key, "mode")) return NULL;
    // A ProArt preset is identified by its high byte; the low one can carry a variant this program
    // does not know.
    for (const Choice *c = f->choices, *end = c + f->choice_count; c < end; c++)
        if (c->raw >> 8 == value >> 8) return c;
    return NULL;
}
u16 display_scale(const Feature *f, ProductLine line, bool new_table, u16 max) {
    bool proart = line == LINE_PROART, mainstream = line == LINE_MAINSTREAM;
    switch (f->code) {
    case VCP_SAT_RED:
    case VCP_SAT_YELLOW:
    case VCP_SAT_GREEN:
    case VCP_SAT_BLUE: return mainstream && max <= 10 ? 10 : 1;
    case VCP_SHARPNESS: return proart && max <= 10 ? 10 : 1;
    case VCP_OVERDRIVE: return (proart || mainstream || !new_table) && max <= 5 ? 20 : 1;
    case VCP_BLACK_SIGNAL: return proart && max > 0 && max < 100 ? 10 : 1;
    default: return 1;
    }
}
// Monitors use both the standard numbers and ASUS's own.
int orientation_degrees(u16 vcp_value) {
    switch (vcp_value & 0xFF) {
    case 1:
    case 0xF1: return 0;
    case 2:
    case 0xF3: return 90;
    case 3:
    case 0xF2: return 180;
    case 4:
    case 0xF0: return 270;
    default: return -1;
    }
}
