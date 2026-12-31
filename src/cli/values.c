#include "parser.h"
#include "base/number.h"
#include "base/text.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

// ---- one value

// A whole number with an optional sign. Returns the reason when it is none, or NULL.
static const char *read_integer(Arena *a, const char *text, u32 max, u32 *out) {
    if (!*text) return "cannot parse integer from empty string";
    const char *digits = text + (*text == '-' || *text == '+');
    if (!*digits) return "invalid digit found in string";
    for (const char *c = digits; *c; c++)
        if (!is_digit(*c)) return "invalid digit found in string";
    errno = 0;
    long long value = strtoll(text, NULL, 10);
    if (errno == ERANGE && value < 0) return "number too small to fit in target type";
    if (errno == ERANGE) return "number too large to fit in target type";
    if (value < 0 || value > max) return str_fmt(a, "%lld is not in 0..=%u", value, max);
    *out = (u32)value;
    return NULL;
}

static const char *read_real(const char *text, double *out) {
    if (!*text) return "cannot parse float from empty string";
    const char *word = text + (*text == '-' || *text == '+');
    bool is_word = str_eqi(word, "nan") || str_eqi(word, "inf") || str_eqi(word, "infinity");
    // strtod also knows hexadecimal, which does not belong here.
    bool is_decimal = strspn(word, "0123456789.eE+-") == strlen(word);
    return (is_word || is_decimal) && parse_double(text, out) ? NULL : "invalid float literal";
}

bool read_value(Parser *p, const Level *l, ValueKind kind, const char *label, const char *text,
                Value *out) {
    *out = (Value){.is_given = true, .text = text};
    // A path may hold any bytes.
    if (kind == VALUE_PATH) return *text || reject_missing_value(p, label);
    if (!str_eq(printable(p, text), text)) {
        return reject(p, "invalid UTF-8 was detected in one or more arguments", NULL,
                      usage_of(p, l));
    }
    const char *problem = NULL;
    switch (kind) {
    case VALUE_TEXT:
    case VALUE_PATH: break;
    case VALUE_U8: problem = read_integer(p->a, text, UINT8_MAX, &out->number); break;
    case VALUE_U16: problem = read_integer(p->a, text, UINT16_MAX, &out->number); break;
    case VALUE_U32: problem = read_integer(p->a, text, UINT32_MAX, &out->number); break;
    case VALUE_REAL: problem = read_real(text, &out->real); break;
    }
    if (!problem) return true;
    return reject(p, str_fmt(p->a, "invalid value '%s' for '%s': %s", text, label, problem), NULL,
                  NULL);
}

// ---- all of them

static void fill_common(const Value *options, Command *out) {
    const Value *bus = &options[OPT_BUS], *stretch = &options[OPT_SLEEP_MULT];
    out->display = options[OPT_DISPLAY].text;
    out->json = options[OPT_JSON].is_given;
    out->ddc = DDC_DEFAULTS;
    if (bus->is_given) out->ddc.bus = (int)MIN(bus->number, INT32_MAX);
    if (stretch->is_given) out->ddc.sleep_multiplier = stretch->real;
    out->ddc.no_cache = options[OPT_NO_CACHE].is_given;
    out->ddc.verbose = options[OPT_VERBOSE].is_given;
}

static Query query_from(const Parser *p, QueryKind kind) {
    Query query = {.kind = kind};
    const char *first = p->arguments[0].text, *second = p->arguments[1].text;
    switch (kind) {
    case QUERY_MONITORS: break;
    case QUERY_STATUS: query.status.all = p->options[OPT_ALL].is_given; break;
    case QUERY_GET: query.get.key = first; break;
    case QUERY_SET:
        query.set.key = first;
        query.set.value = second;
        query.set.force = p->options[OPT_FORCE].is_given;
        break;
    case QUERY_APPLY_PROFILE: query.apply_profile.name = first; break;
    }
    return query;
}

void fill_command(const Parser *p, CommandId id, Command *out) {
    const Value *arguments = p->arguments, *options = p->options;
    *out = (Command){.id = id};
    fill_common(options, out);
    switch (id) {
    case CMD_LIST: out->query = query_from(p, QUERY_MONITORS); break;
    case CMD_STATUS: out->query = query_from(p, QUERY_STATUS); break;
    case CMD_GET: out->query = query_from(p, QUERY_GET); break;
    case CMD_SET: out->query = query_from(p, QUERY_SET); break;
    case CMD_PROFILE_APPLY: out->query = query_from(p, QUERY_APPLY_PROFILE); break;

    case CMD_FEATURES: out->features.all = options[OPT_ALL].is_given; break;
    case CMD_RAW:
        out->raw.code = arguments[0].text;
        out->raw.value = arguments[1].text;
        break;
    case CMD_FIRMWARE_CHECK: out->firmware_check.folder = options[OPT_DOWNLOAD].text; break;
    case CMD_COLOR_REPORT: out->color_report.file = options[OPT_OUT].text; break;

    case CMD_PROFILE_SAVE: out->profile_save.name = arguments[0].text; break;
    case CMD_PROFILE_DELETE: out->profile_delete.name = arguments[0].text; break;
    case CMD_PROFILE_EXPORT:
        out->profile_export.name = arguments[0].text;
        out->profile_export.file = arguments[1].text;
        out->profile_export.for_displaywidget = options[OPT_DWC].is_given;
        break;
    case CMD_PROFILE_IMPORT: out->profile_import.file = arguments[0].text; break;

    case CMD_LIGHTBAR_WHITE:
        out->lightbar_white.brightness = (u8)arguments[0].number;
        out->lightbar_white.kelvin = (u16)arguments[1].number;
        break;
    case CMD_LIGHTBAR_RGB:
        out->lightbar_rgb.effect = arguments[0].text;
        out->lightbar_rgb.r = (u8)arguments[1].number;
        out->lightbar_rgb.g = (u8)arguments[2].number;
        out->lightbar_rgb.b = (u8)arguments[3].number;
        break;
    case CMD_LIGHTBAR_PRESET: out->lightbar_preset.name = arguments[0].text; break;
    case CMD_DIAL_MODE: out->dial_mode.mode = arguments[0].text; break;
    case CMD_DIAL_VIBRATION: out->dial_vibration.state = arguments[0].text; break;

    case CMD_OS_HDR: out->os_hdr.state = arguments[0].text; break;
    case CMD_OS_ROTATE: out->os_rotate.degrees = (u16)arguments[0].number; break;
    case CMD_OS_THEME:
        out->os_theme.target = arguments[0].text;
        out->os_theme.mode = arguments[1].text;
        break;
    case CMD_OS_TASKBAR: out->os_taskbar.state = arguments[0].text; break;
    case CMD_ICC_INSTALL: out->icc_install.file = arguments[0].text; break;
    case CMD_UPDATE: out->update.only_check = options[OPT_CHECK].is_given; break;

    // Nothing of their own.
    case CMD_DEBUG:
    case CMD_CAPS:
    case CMD_REPORT:
    case CMD_PROFILE_LIST:
    case CMD_LIGHTBAR_STATUS:
    case CMD_LIGHTBAR_FRONT_OFF:
    case CMD_LIGHTBAR_RGB_OFF:
    case CMD_LIGHTBAR_OFF:
    case CMD_DIAL_STATUS:
    case CMD_ZENSCREEN:
    case CMD_OS_INFO:
    case CMD_ICC_LIST: break;
    }
}
