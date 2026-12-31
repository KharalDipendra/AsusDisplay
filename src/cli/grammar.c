#include "grammar.h"
#include "base/text.h"

// ---- options

static const Option OPTIONS[OPTION_COUNT] = {
    [OPT_DISPLAY] =
        {"display", 'd', "DISPLAY", VALUE_TEXT,
         "Monitor: index from 'list', part of the model name, serial, id, connector, or 'all'"},
    [OPT_ALL] = {"all", 'a', NULL, 0, "Also show features the monitor doesn't advertise"},
    [OPT_FORCE] = {"force", 'f', NULL, 0,
                   "Allow disruptive settings and values the monitor doesn't advertise"},
    [OPT_BUS] = {"bus", 'b', "BUS", VALUE_U32, "Use /dev/i2c-N and skip discovery"},
    [OPT_SLEEP_MULT] = {"sleep-mult", 0, "SLEEP_MULT", VALUE_REAL,
                        "Scale DDC/CI delays; try 2 if reads fail [default: 1]"},
    [OPT_NO_CACHE] = {"no-cache", 0, NULL, 0,
                      "Ignore cached monitor capabilities and re-read over DDC/CI"},
    [OPT_JSON] = {"json", 0, NULL, 0, "Output JSON instead of human-readable text"},
    [OPT_VERBOSE] = {"verbose", 'v', NULL, 0, "Show bus discovery"},
    [OPT_HELP] = {"help", 'h', NULL, 0, "Print help"},
    [OPT_VERSION] = {"version", 'V', NULL, 0, "Print version"},
    [OPT_DWC] = {"dwc", 0, NULL, 0, "Export in ASUS DisplayWidget Center (DWC) native JSON format"},
    [OPT_DOWNLOAD] = {"download", 0, "DOWNLOAD", VALUE_PATH,
                      "Download the update archive into this directory if available"},
    [OPT_OUT] = {"out", 0, "OUT", VALUE_PATH,
                 "Optional path to export a printable HTML+SVG report"},
    [OPT_CHECK] = {"check", 0, NULL, 0, "Only check for updates without downloading or installing"},
};

// ---- commands

#define ARGUMENT(text, what, ...) \
    { .name = text, .kind = what, __VA_ARGS__ }
#define ARGUMENTS(...)                            \
    .arguments = (const Argument[]){__VA_ARGS__}, \
    .argument_count = COUNT(((const Argument[]){__VA_ARGS__}))

#define HELP_ENTRY                                                                            \
    {                                                                                         \
        .name = "help", .about = "Print this message or the help of the given subcommand(s)", \
        .is_help = true                                                                       \
    }

static const Syntax LIGHTBAR[] = {
    {.name = "status",
     .about = "Read connected light bar hardware status and zones",
     .id = CMD_LIGHTBAR_STATUS},
    {.name = "white",
     .alias = "front",
     .about = "Front white light: brightness 0-100, temperature 2700-6500 K",
     .id = CMD_LIGHTBAR_WHITE,
     ARGUMENTS(ARGUMENT("BRIGHTNESS", VALUE_U8), ARGUMENT("KELVIN", VALUE_U16))},
    {.name = "front-off",
     .about = "Turn the front white light off without changing back RGB",
     .id = CMD_LIGHTBAR_FRONT_OFF},
    {.name = "rgb",
     .about =
         "Back Aura RGB colour: effect is static/breath/strobe/cycle/rainbow, then R G B (0-255)",
     .id = CMD_LIGHTBAR_RGB,
     ARGUMENTS(ARGUMENT("EFFECT", VALUE_TEXT), ARGUMENT("R", VALUE_U8), ARGUMENT("G", VALUE_U8),
               ARGUMENT("B", VALUE_U8))},
    {.name = "rgb-off",
     .about = "Turn the back Aura RGB light off without changing front white light",
     .id = CMD_LIGHTBAR_RGB_OFF},
    {.name = "preset",
     .about = "Apply a saved light bar preset by name (e.g. Reading, Gaming, Night)",
     .id = CMD_LIGHTBAR_PRESET,
     ARGUMENTS(ARGUMENT("NAME", VALUE_TEXT))},
    {.name = "off", .about = "Turn both light bar zones off", .id = CMD_LIGHTBAR_OFF},
    HELP_ENTRY,
    {0},
};

static const Syntax PROFILE[] = {
    {.name = "list", .about = "List saved profiles", .id = CMD_PROFILE_LIST},
    {.name = "save",
     .about = "Save current monitor settings as a profile",
     .id = CMD_PROFILE_SAVE,
     ARGUMENTS(ARGUMENT("NAME", VALUE_TEXT))},
    {.name = "apply",
     .about = "Apply a saved profile to the monitor",
     .id = CMD_PROFILE_APPLY,
     ARGUMENTS(ARGUMENT("NAME", VALUE_TEXT))},
    {.name = "delete",
     .about = "Delete a saved profile",
     .id = CMD_PROFILE_DELETE,
     ARGUMENTS(ARGUMENT("NAME", VALUE_TEXT))},
    {.name = "export",
     .about = "Export a saved profile to a JSON file",
     .id = CMD_PROFILE_EXPORT,
     ARGUMENTS(ARGUMENT("NAME", VALUE_TEXT), ARGUMENT("FILE", VALUE_PATH)),
     .own_option = OPT_DWC},
    {.name = "import",
     .about = "Import a profile from a JSON file",
     .id = CMD_PROFILE_IMPORT,
     ARGUMENTS(ARGUMENT("FILE", VALUE_PATH))},
    HELP_ENTRY,
    {0},
};

static const Syntax FIRMWARE[] = {
    {.name = "check",
     .about = "Probe ASUS CDN for newer scalar/MCU firmware",
     .id = CMD_FIRMWARE_CHECK,
     .own_option = OPT_DOWNLOAD},
    HELP_ENTRY,
    {0},
};

static const Syntax ICC[] = {
    {.name = "list", .about = "List installed .icc / .icm profiles", .id = CMD_ICC_LIST},
    {.name = "install",
     .about = "Install an .icc / .icm color profile",
     .id = CMD_ICC_INSTALL,
     ARGUMENTS(ARGUMENT("FILE", VALUE_PATH))},
    HELP_ENTRY,
    {0},
};

static const Syntax DIAL[] = {
    {.name = "status",
     .about = "Read connected CaliContrO MCA02 dial status and settings",
     .id = CMD_DIAL_STATUS},
    {.name = "mode",
     .about = "Set dial mode: ms | asus | osd (calicontrol) | calibration",
     .id = CMD_DIAL_MODE,
     ARGUMENTS(ARGUMENT("MODE", VALUE_TEXT))},
    {.name = "vibration",
     .about = "Enable or disable dial haptic vibration (on/off)",
     .id = CMD_DIAL_VIBRATION,
     ARGUMENTS(ARGUMENT("STATE", VALUE_TEXT))},
    HELP_ENTRY,
    {0},
};

static const Syntax OS[] = {
    {.name = "info",
     .about = "Show OS display geometry, HDR state, themes, and taskbar auto-hide",
     .id = CMD_OS_INFO},
    {.name = "hdr",
     .about = "Enable or disable OS HDR for the selected monitor (on/off)",
     .id = CMD_OS_HDR,
     ARGUMENTS(ARGUMENT("STATE", VALUE_TEXT))},
    {.name = "rotate",
     .about = "Rotate the selected monitor (0, 90, 180, or 270 degrees)",
     .id = CMD_OS_ROTATE,
     ARGUMENTS(ARGUMENT("DEGREES", VALUE_U16))},
    {.name = "theme",
     .about = "Set OS light/dark theme for system, app, or both",
     .id = CMD_OS_THEME,
     ARGUMENTS(ARGUMENT("TARGET", VALUE_TEXT, .help = "Target: system | app | both"),
               ARGUMENT("MODE", VALUE_TEXT, .help = "Mode: light | dark"))},
    {.name = "taskbar-autohide",
     .about = "Enable or disable Windows taskbar auto-hide (on/off)",
     .id = CMD_OS_TASKBAR,
     ARGUMENTS(ARGUMENT("STATE", VALUE_TEXT))},
    HELP_ENTRY,
    {0},
};

static const Syntax COMMANDS[] = {
    {.name = "list", .about = "List monitors", .id = CMD_LIST},
    {.name = "status", .about = "Show every setting and its value", .id = CMD_STATUS},
    {.name = "features",
     .about = "Show feature names, VCP codes and accepted values",
     .id = CMD_FEATURES},
    {.name = "get",
     .about = "Read a setting",
     .id = CMD_GET,
     ARGUMENTS(ARGUMENT("FEATURE", VALUE_TEXT))},
    {.name = "set",
     .about = "Change a setting",
     .id = CMD_SET,
     ARGUMENTS(ARGUMENT("FEATURE", VALUE_TEXT),
               ARGUMENT("VALUE", VALUE_TEXT, .may_be_negative = true))},
    {.name = "debug",
     .about = "List settings the monitor doesn't expose, and why",
     .id = CMD_DEBUG},
    {.name = "caps", .about = "Print the monitor's capabilities string", .id = CMD_CAPS},
    {.name = "raw",
     .about = "Read or write any VCP code, without checks",
     .id = CMD_RAW,
     ARGUMENTS(ARGUMENT("CODE", VALUE_TEXT), ARGUMENT("VALUE", VALUE_TEXT, .is_optional = true))},
    {.name = "lightbar",
     .about = "Control the monitor light bar (USB HID 0b05:1ac8)",
     .children = LIGHTBAR},
    {.name = "profile", .about = "Manage saved monitor profiles", .children = PROFILE},
    {.name = "report", .about = "Generate a Markdown device support report", .id = CMD_REPORT},
    {.name = "firmware",
     .about = "Check ASUS public CDN for monitor firmware updates",
     .children = FIRMWARE},
    {.name = "color-report",
     .about = "Fetch factory color calibration report by monitor serial number",
     .id = CMD_COLOR_REPORT,
     .own_option = OPT_OUT},
    {.name = "icc", .about = "Manage OS color calibration (.icc / .icm) profiles", .children = ICC},
    {.name = "dial",
     .about = "Control the ASUS ProArt CaliContrO MCA02 USB HID Dial (0b05:1ce0)",
     .children = DIAL},
    {.name = "zenscreen",
     .about = "Show ZenScreen portable monitor battery and USB-PD power status",
     .id = CMD_ZENSCREEN},
    {.name = "os",
     .about = "Query or toggle OS display, HDR, rotation, theme, and taskbar settings",
     .children = OS},
    {.name = "update",
     .about = "Check for or install AsusDisplay updates from GitHub Releases",
     .id = CMD_UPDATE,
     .own_option = OPT_CHECK},
    HELP_ENTRY,
    {0},
};

const Syntax ROOT = {
    .name = "asusdisplay", .about = "Control ASUS monitors over DDC/CI", .children = COMMANDS};

// ---- looking things up

const Option *option_info(OptionId id) {
    return &OPTIONS[id];
}

bool options_have(const OptionList *list, OptionId id) {
    for (size_t i = 0; i < list->count; i++)
        if (list->at[i] == id) return true;
    return false;
}

void options_add(OptionList *list, OptionId id) {
    if (!options_have(list, id)) list->at[list->count++] = id;
}

void options_remove(OptionList *list, OptionId id) {
    size_t kept = 0;
    for (size_t i = 0; i < list->count; i++)
        if (list->at[i] != id) list->at[kept++] = list->at[i];
    list->count = kept;
}

const Syntax *find_child(const Syntax *s, const char *name) {
    for (const Syntax *child = s->children; child && child->name; child++) {
        if (str_eq(child->name, name) || (child->alias && str_eq(child->alias, name))) return child;
    }
    return NULL;
}

OptionList options_of(const Syntax *s) {
    OptionList list = {0};
    if (s->own_option) options_add(&list, s->own_option);
    for (OptionId id = FIRST_COMMON; id <= LAST_COMMON; id++)
        options_add(&list, id);
    options_add(&list, OPT_HELP);
    if (s == &ROOT) options_add(&list, OPT_VERSION);
    return list;
}
