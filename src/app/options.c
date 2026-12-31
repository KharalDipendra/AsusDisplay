#include "options.h"
#include "base/number.h"
#include "base/text.h"
#include "version.h"

const char OPTIONS_HELP[] =
    "AsusDisplay " ASUSDISPLAY_VERSION "\n\n"
    "Usage: asusdisplay-gui [OPTIONS]\n\n"
    "Options:\n"
    "  --tray, --minimized     Start hidden in the system tray\n"
    "  -m, --monitor <INDEX>   Open on a specific monitor tab (0-based)\n"
    "  -p, --page <PAGE>       Open on a specific page (picture, color, gaming, oled-care, "
    "spatial, inputs, hotkeys, system, lightbar, proart, zenscreen, profiles, settings)\n"
    "  --all-vcp               Also show unsupported settings\n"
    "  -V, --version           Print version\n"
    "  -h, --help              Print help\n";

typedef struct {
    const char *const *words;
    int count;
} CommandLine;

static bool has_option(CommandLine c, const char *name) {
    for (int i = 1; i < c.count; i++)
        if (str_eq(c.words[i], name)) return true;
    return false;
}

static const char *option_value(CommandLine c, const char *brief, const char *name) {
    for (int i = 1; i + 1 < c.count; i++)
        if (str_eq(c.words[i], brief) || str_eq(c.words[i], name)) return c.words[i + 1];
    return NULL;
}

static int monitor_number(const char *text) {
    i64 number;
    bool fits = text && parse_number(text, &number) && number >= 0 && number < INT32_MAX;
    return fits ? (int)number : NO_MONITOR;
}

StartOptions options_read(const char *const *words, int count) {
    CommandLine c = {words, count};
    if (has_option(c, "-h") || has_option(c, "--help"))
        return (StartOptions){.kind = START_FOR_HELP};
    if (has_option(c, "-V") || has_option(c, "--version"))
        return (StartOptions){.kind = START_FOR_VERSION};
    return (StartOptions){.kind = START_APP,
                          .app = {
                              // Older versions wrote --background into the autostart entry.
                              .hidden = has_option(c, "--tray") || has_option(c, "--minimized")
                                        || has_option(c, "--background"),
                              .list_missing = has_option(c, "--all-vcp"),
                              .monitor = monitor_number(option_value(c, "-m", "--monitor")),
                              .page = option_value(c, "-p", "--page"),
                          }};
}
