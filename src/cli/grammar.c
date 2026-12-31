#include "grammar.h"
#include "base/buf.h"
#include "base/text.h"
#include <string.h>

// ---- options

static const Option OPTIONS[MAX_OPTIONS] = {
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

#define HELP_ENTRY                                                                            \
    {                                                                                         \
        .name = "help", .about = "Print this message or the help of the given subcommand(s)", \
        .id = CMD_HELP                                                                        \
    }

static const Command LIGHTBAR[] = {
    {.name = "status",
     .about = "Read connected light bar hardware status and zones",
     .id = CMD_LIGHTBAR_STATUS},
    {.name = "white",
     .alias = "front",
     .about = "Front white light: brightness 0-100, temperature 2700-6500 K",
     .id = CMD_LIGHTBAR_WHITE,
     .arguments = {{"BRIGHTNESS", VALUE_U8}, {"KELVIN", VALUE_U16}}},
    {.name = "front-off",
     .about = "Turn the front white light off without changing back RGB",
     .id = CMD_LIGHTBAR_FRONT_OFF},
    {.name = "rgb",
     .about =
         "Back Aura RGB colour: effect is static/breath/strobe/cycle/rainbow, then R G B (0-255)",
     .id = CMD_LIGHTBAR_RGB,
     .arguments = {{"EFFECT", VALUE_TEXT}, {"R", VALUE_U8}, {"G", VALUE_U8}, {"B", VALUE_U8}}},
    {.name = "rgb-off",
     .about = "Turn the back Aura RGB light off without changing front white light",
     .id = CMD_LIGHTBAR_RGB_OFF},
    {.name = "preset",
     .about = "Apply a saved light bar preset by name (e.g. Reading, Gaming, Night)",
     .id = CMD_LIGHTBAR_PRESET,
     .arguments = {{"NAME", VALUE_TEXT}}},
    {.name = "off", .about = "Turn both light bar zones off", .id = CMD_LIGHTBAR_OFF},
    HELP_ENTRY,
    {0},
};

static const Command PROFILE[] = {
    {.name = "list", .about = "List saved profiles", .id = CMD_PROFILE_LIST},
    {.name = "save",
     .about = "Save current monitor settings as a profile",
     .id = CMD_PROFILE_SAVE,
     .arguments = {{"NAME", VALUE_TEXT}}},
    {.name = "apply",
     .about = "Apply a saved profile to the monitor",
     .id = CMD_PROFILE_APPLY,
     .arguments = {{"NAME", VALUE_TEXT}}},
    {.name = "delete",
     .about = "Delete a saved profile",
     .id = CMD_PROFILE_DELETE,
     .arguments = {{"NAME", VALUE_TEXT}}},
    {.name = "export",
     .about = "Export a saved profile to a JSON file",
     .id = CMD_PROFILE_EXPORT,
     .arguments = {{"NAME", VALUE_TEXT}, {"FILE", VALUE_PATH}},
     .own_option = OPT_DWC},
    {.name = "import",
     .about = "Import a profile from a JSON file",
     .id = CMD_PROFILE_IMPORT,
     .arguments = {{"FILE", VALUE_PATH}}},
    HELP_ENTRY,
    {0},
};

static const Command FIRMWARE[] = {
    {.name = "check",
     .about = "Probe ASUS CDN for newer scalar/MCU firmware",
     .id = CMD_FIRMWARE_CHECK,
     .own_option = OPT_DOWNLOAD},
    HELP_ENTRY,
    {0},
};

static const Command ICC[] = {
    {.name = "list", .about = "List installed .icc / .icm profiles", .id = CMD_ICC_LIST},
    {.name = "install",
     .about = "Install an .icc / .icm color profile",
     .id = CMD_ICC_INSTALL,
     .arguments = {{"FILE", VALUE_PATH}}},
    HELP_ENTRY,
    {0},
};

static const Command DIAL[] = {
    {.name = "status",
     .about = "Read connected CaliContrO MCA02 dial status and settings",
     .id = CMD_DIAL_STATUS},
    {.name = "mode",
     .about = "Set dial mode: ms | asus | osd (calicontrol) | calibration",
     .id = CMD_DIAL_MODE,
     .arguments = {{"MODE", VALUE_TEXT}}},
    {.name = "vibration",
     .about = "Enable or disable dial haptic vibration (on/off)",
     .id = CMD_DIAL_VIBRATION,
     .arguments = {{"STATE", VALUE_TEXT}}},
    HELP_ENTRY,
    {0},
};

static const Command OS[] = {
    {.name = "info",
     .about = "Show OS display geometry, HDR state, themes, and taskbar auto-hide",
     .id = CMD_OS_INFO},
    {.name = "hdr",
     .about = "Enable or disable OS HDR for the selected monitor (on/off)",
     .id = CMD_OS_HDR,
     .arguments = {{"STATE", VALUE_TEXT}}},
    {.name = "rotate",
     .about = "Rotate the selected monitor (0, 90, 180, or 270 degrees)",
     .id = CMD_OS_ROTATE,
     .arguments = {{"DEGREES", VALUE_U16}}},
    {.name = "theme",
     .about = "Set OS light/dark theme for system, app, or both",
     .id = CMD_OS_THEME,
     .arguments = {{"TARGET", VALUE_TEXT, "Target: system | app | both"},
                   {"MODE", VALUE_TEXT, "Mode: light | dark"}}},
    {.name = "taskbar-autohide",
     .about = "Enable or disable Windows taskbar auto-hide (on/off)",
     .id = CMD_OS_TASKBAR,
     .arguments = {{"STATE", VALUE_TEXT}}},
    HELP_ENTRY,
    {0},
};

static const Command COMMANDS[] = {
    {.name = "list", .about = "List monitors", .id = CMD_LIST},
    {.name = "status", .about = "Show every setting and its value", .id = CMD_STATUS},
    {.name = "features",
     .about = "Show feature names, VCP codes and accepted values",
     .id = CMD_FEATURES},
    {.name = "get",
     .about = "Read a setting",
     .id = CMD_GET,
     .arguments = {{"FEATURE", VALUE_TEXT}}},
    {.name = "set",
     .about = "Change a setting",
     .id = CMD_SET,
     .arguments = {{"FEATURE", VALUE_TEXT}, {"VALUE", VALUE_TEXT, .may_be_negative = true}}},
    {.name = "debug",
     .about = "List settings the monitor doesn't expose, and why",
     .id = CMD_DEBUG},
    {.name = "caps", .about = "Print the monitor's capabilities string", .id = CMD_CAPS},
    {.name = "raw",
     .about = "Read or write any VCP code, without checks",
     .id = CMD_RAW,
     .arguments = {{"CODE", VALUE_TEXT}, {"VALUE", VALUE_TEXT, .optional = true}}},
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

const Command ROOT = {
    .name = "asusdisplay", .about = "Control ASUS monitors over DDC/CI", .children = COMMANDS};

// ---- looking things up

const Option *option_info(OptionId id) {
    return &OPTIONS[id];
}

size_t argument_count(const Command *c) {
    size_t n = 0;
    while (c->arguments[n].name)
        n++;
    return n;
}

const Command *find_child(const Command *c, const char *name) {
    for (const Command *child = c->children; child && child->name; child++) {
        if (str_eq(child->name, name) || (child->alias && str_eq(child->alias, name))) return child;
    }
    return NULL;
}

size_t options_of(const Command *c, OptionId out[MAX_OPTIONS]) {
    size_t n = 0;
    if (c->own_option) out[n++] = c->own_option;
    for (OptionId id = FIRST_COMMON; id <= LAST_COMMON; id++)
        out[n++] = id;
    out[n++] = OPT_HELP;
    if (c == &ROOT) out[n++] = OPT_VERSION;
    return n;
}

const char *option_label(Arena *a, OptionId id) {
    const Option *o = &OPTIONS[id];
    return o->value ? str_fmt(a, "--%s <%s>", o->name, o->value) : str_fmt(a, "--%s", o->name);
}

const char *argument_label(Arena *a, const Argument *arg, bool required) {
    return str_fmt(a, required ? "<%s>" : "[%s]", arg->name);
}

// ---- help

const char *plain_usage(Arena *a, const Command *c, const char *path) {
    Buf b = {.arena = a};
    if (c->id == CMD_HELP) return str_fmt(a, "%s [COMMAND]...", path);
    buf_fmt(&b, "%s [OPTIONS]", path);
    for (const Argument *arg = c->arguments; arg->name; arg++)
        buf_fmt(&b, " %s", argument_label(a, arg, !arg->optional));
    if (c->children) buf_puts(&b, " <COMMAND>");
    return buf_str(&b);
}

static void write_children(Buf *b, const Command *c) {
    int width = 0;
    for (const Command *child = c->children; child->name; child++)
        width = MAX(width, (int)strlen(child->name));
    buf_puts(b, "\nCommands:\n");
    for (const Command *child = c->children; child->name; child++)
        buf_fmt(b, "  %-*s  %s\n", width, child->name, child->about);
}

static void write_arguments(Buf *b, const Command *c) {
    int width = 0;
    for (const Argument *arg = c->arguments; arg->name; arg++)
        width = MAX(width, (int)strlen(arg->name) + 2);
    buf_puts(b, "\nArguments:\n");
    for (const Argument *arg = c->arguments; arg->name; arg++) {
        buf_fmt(b, "  %-*s  %s\n", width, argument_label(b->arena, arg, !arg->optional),
                arg->help ? arg->help : "");
    }
}

static void write_options(Buf *b, const Command *c) {
    enum { WIDTH = 25 }; // "--sleep-mult <SLEEP_MULT>", the longest one, which every command takes
    OptionId ids[MAX_OPTIONS];
    size_t count = options_of(c, ids);
    buf_puts(b, "\nOptions:\n");
    for (size_t i = 0; i < count; i++) {
        const Option *o = &OPTIONS[ids[i]];
        if (o->letter)
            buf_fmt(b, "  -%c, ", o->letter);
        else
            buf_puts(b, "      ");
        buf_fmt(b, "%-*s  %s\n", WIDTH, option_label(b->arena, ids[i]), o->help);
    }
}

const char *help_text(Arena *a, const Command *c, const char *path) {
    Buf b = {.arena = a};
    buf_fmt(&b, "%s\n\nUsage: %s\n", c->about, plain_usage(a, c, path));
    if (c->id == CMD_HELP) {
        buf_puts(&b, "\nArguments:\n  [COMMAND]...  Print help for the subcommand(s)\n");
        return buf_str(&b);
    }
    if (c->children) write_children(&b, c);
    if (c->arguments[0].name) write_arguments(&b, c);
    write_options(&b, c);
    if (c == &ROOT)
        buf_puts(&b,
                 "\nValues: 50, +5, -10, 0x32, a choice name from 'features', or on/off/toggle.\n");
    return buf_str(&b);
}
