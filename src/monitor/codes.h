// The numbers under which a monitor keeps its values. Most of those below 0xE0 are from the VESA
// MCCS standard. The others are ASUS's own; docs/PROTOCOL.md has the ones that are not used here.
#pragma once
#include "base/types.h"

enum {
    // Factory resets: everything, brightness and contrast, geometry, colour, TV.
    VCP_RESET_ALL = 0x04,
    VCP_RESET_LUMINANCE = 0x05,
    VCP_RESET_GEOMETRY = 0x06,
    VCP_RESET_COLOR = 0x08,
    VCP_RESET_TV = 0x0A,
    VCP_DIAL_OWNER = 0x0F,
    VCP_BRIGHTNESS = 0x10,
    VCP_CONTRAST = 0x12,
    VCP_COLOR_TEMP = 0x14,
    VCP_RED_GAIN = 0x16,
    VCP_GREEN_GAIN = 0x18,
    VCP_BLUE_GAIN = 0x1A,
    VCP_SAT_RED = 0x59,
    VCP_SAT_YELLOW = 0x5A,
    VCP_SAT_GREEN = 0x5B,
    VCP_SAT_CYAN = 0x5C,
    VCP_SAT_BLUE = 0x5D,
    VCP_SAT_MAGENTA = 0x5E,
    VCP_INPUT = 0x60,
    VCP_VOLUME = 0x62,
    VCP_LEVEL_ROLL = 0x67,
    VCP_LEVEL_YAW = 0x68,
    VCP_LEVEL_PITCH = 0x69,
    VCP_BACKLIGHT = 0x6B,
    VCP_RED_OFFSET = 0x6C,
    VCP_GREEN_OFFSET = 0x6E,
    VCP_BLUE_OFFSET = 0x70,
    VCP_GAMMA = 0x72,
    VCP_MCU_FIRMWARE = 0x79,
    VCP_SIDE_VIEW = 0x79, // on a dock
    VCP_3D_MODE = 0x7A,
    VCP_SCREEN_SIZE = 0x7C,
    VCP_SCREEN_DISTANCE = 0x7D,
    VCP_TEXT_OPTIMIZATION = 0x81,
    VCP_ELECTROCHROMIC = 0x83,
    VCP_3D_EFFECT = 0x85,
    VCP_SHARPNESS = 0x87,
    VCP_SATURATION = 0x8A,
    VCP_MUTE = 0x8D,
    VCP_HUE = 0x90,
    VCP_ORIENTATION = 0xAA,
    VCP_USAGE_TIME = 0xC0,
    VCP_OSD_LANGUAGE = 0xCC,
    VCP_ASPECT_RATIO = 0xD3,
    VCP_BATTERY = 0xD5,
    VCP_POWER = 0xD6,
    VCP_PD_IN = 0xD8,
    VCP_PD_OUT = 0xD9,
    // The picture mode in the low byte, on new gaming monitors the colour space in the high one.
    VCP_MODE = 0xDC,
    VCP_OVERDRIVE = 0xE0,
    VCP_POWER_SAVING = 0xE1,
    VCP_HDR = 0xE2,
    VCP_CROSSHAIR = 0xE3,
    VCP_PROART_PRESET = 0xE3, // on a ProArt
    VCP_TIMER = 0xE4,
    VCP_INPUT_RANGE = 0xE4, // on a ProArt
    VCP_SHADOW_BOOST = 0xE5,
    VCP_DYNAMIC_DIMMING = 0xE5, // on a ProArt
    VCP_BLUE_LIGHT = 0xE6,
    VCP_DISPLAY_ALIGNMENT = 0xE7,
    VCP_GAMEPLUS_POSITION = 0xE8,
    VCP_OSD_LOOK = 0xE9, // the menu's time-out and transparency, a byte each
    VCP_FPS_COUNTER = 0xEA,
    VCP_OSD_KEYS = 0xEB,
    VCP_RESET_MODE = 0xEC,
    VCP_REST_REMINDER = 0xED,
    VCP_PROXIMITY = 0xED, // where there is a sensor: distance and minutes, a byte each
    VCP_ELMB = 0xEE,
    VCP_VERSION = 0xEF, // the vendor, and the version of the ASUS codes as the maximum
    VCP_BLACK_SIGNAL = 0xF2,
    VCP_DUO_LAYOUT = 0xF2, // on a ZenScreen Duo: how many screens, and what they show
    VCP_KVM = 0xF3,
    VCP_PIP_LAYOUT = 0xF4,
    VCP_PIP_SOURCES = 0xF5,
    VCP_PIP_MODES = 0xF6,
    VCP_CLEANING_REMINDER = 0xF8,
    VCP_SCREEN_MOVE = 0xF9,
    VCP_CUSTOMIZED = 0xFA,
    VCP_OSD_SHORTCUTS = 0xFB,
    VCP_SYSTEM_SWITCHES = 0xFC, // one bit each
    VCP_SWITCHES = 0xFD,        // one bit each
    VCP_FIRMWARE = 0xFF,

    // What some codes mean in the legacy layout.
    VCP_LEGACY_ASCR = 0xE1,
    VCP_LEGACY_POWER_SAVING = 0xEE,
    VCP_LEGACY_HDR = 0xF8,

    // And in the DisplayWidget one.
    VCP_DW_CROSSHAIR_X = 0x95,
    VCP_DW_CROSSHAIR_Y = 0x96,
    VCP_DW_TIMER_X = 0x97, // the FPS counter's place too
    VCP_DW_TIMER_Y = 0x98,
    VCP_DW_OVERDRIVE = 0xE2,
    VCP_DW_ASCR = 0xE4,
    VCP_DW_CROSSHAIR = 0xEC,
    VCP_DW_TIMER = 0xEE,
    VCP_DW_SHADOW_BOOST = 0xEF,
    VCP_DW_BLUE_LIGHT = 0xF0,
    VCP_DW_FPS_COUNTER = 0xF6,
};

// What VCP_OSD_KEYS takes: the remote control of the monitor's own menu.
typedef enum {
    MENU_CLOSE,
    MENU_OPEN,
    MENU_UP,
    MENU_DOWN,
    MENU_RIGHT,
    MENU_LEFT,
    MENU_ENTER,
    MENU_BACK,
    // These work without the menu.
    MENU_INPUT,
    MENU_QUICKFIT,
    MENU_SHORTCUT_1,
    MENU_SHORTCUT_2,
    MENU_CALIBRATE,
} MenuKey;

// What VCP_KVM takes: which upstream socket has the keyboard and the mouse.
enum { KVM_SMART = 1, KVM_USB_B, KVM_USB_C, KVM_AUTO };

// What ASUS firmware answers for a setting that can't be used now.
enum { VCP_NOT_NOW = 0xFE };
// The bit of VCP_SWITCHES that starts a cleaning cycle.
enum { PIXEL_CLEANING_BIT = 0x0010 };

// ASUS's own codes. On a monitor of another maker they mean something else.
static inline bool code_is_private(u8 code) {
    return code == VCP_MODE || (code >= 0xE0 && code <= 0xFD);
}
