#include "model.h"
#include "base/text.h"
#include <string.h>

const char *model_without_brand(const char *name) {
    while (is_space((u8)*name))
        name++;
    const char *rest = name;
    if (str_startsi(name, "ASUS "))
        rest += 5;
    else if (str_startsi(name, "ROG "))
        rest += 4;
    while (is_space((u8)*rest))
        rest++;
    return *rest ? rest : name;
}

bool model_is(const char *name, const char *other) {
    name = model_without_brand(name);
    return str_startsi(name, other) && is_blank(name + strlen(other));
}

static size_t trimmed_len(const char *s) {
    size_t len = strlen(s);
    while (len && is_space((u8)s[len - 1]))
        len--;
    return len;
}

// The two letters that open every model name.
typedef struct {
    char letters[3];
} Prefix;
static Prefix prefix_of(const char *bare) {
    Prefix p = {{0}};
    if (trimmed_len(bare) >= 2) {
        p.letters[0] = (char)to_lower((u8)bare[0]);
        p.letters[1] = (char)to_lower((u8)bare[1]);
    }
    return p;
}

// `list` has the prefixes one after the other: "vgpgxg".
static bool prefix_in(Prefix p, const char *list) {
    for (; *list; list += 2)
        if (p.letters[0] == list[0] && p.letters[1] == list[1]) return true;
    return false;
}

static ProductLine line_of(const char *bare, bool is_dock) {
    Prefix prefix = prefix_of(bare);
    if (trimmed_len(bare) < 5) return LINE_UNKNOWN;
    if (is_dock || prefix_in(prefix, "vgpgxg")) return LINE_GAMING;
    if (prefix_in(prefix, "vxvpvyvzvuvavtbe")) return LINE_MAINSTREAM;
    if (prefix_in(prefix, "mbmq")) return LINE_PORTABLE;
    if (prefix_in(prefix, "papq")) return LINE_PROART;
    return LINE_UNKNOWN;
}

// Gaming models have a "D" or "W" as the seventh character: XG27AQDMES, PG34WCDM.
static bool has_oled_panel(const char *bare) {
    if (str_findi(bare, "mq")) return true;
    if (!prefix_in(prefix_of(bare), "vgpgxg") || trimmed_len(bare) < 7) return false;
    int seventh = to_lower((u8)bare[6]);
    return seventh == 'd' || seventh == 'w';
}

static bool calibrates_itself(const char *name) {
    static const char *const MODELS[] = {"pa32dc", "pa24us", "pa32ucxr", "pa32uce", "pa27ucge"};
    for (size_t i = 0; i < COUNT(MODELS); i++)
        if (model_is(name, MODELS[i])) return true;
    return false;
}

static u16 traits_of(const char *bare, ProductLine line, bool is_dock) {
    static const u16 BY_LINE[] = {
        [LINE_GAMING] = GAMING, [LINE_MAINSTREAM] = MAINSTREAM, [LINE_PORTABLE] = PORTABLE,
        [LINE_PROART] = PROART, [LINE_UNKNOWN] = UNKNOWN_LINE,
    };
    u16 traits = BY_LINE[line];
    if (is_dock) traits = line == LINE_GAMING ? DOCK : SHORT_DOCK;
    if (line == LINE_PROART) return traits;
    bool warmth = prefix_in(prefix_of(bare), "vxvpvyvzvuvavtvgbemb");
    return traits | (warmth ? NAMES_WARMTH : NAMES_KELVIN);
}

Model model_from_name(const char *name) {
    const char *bare = model_without_brand(name);
    bool is_dock = str_findi(name, "_d") != NULL;
    ProductLine line = line_of(bare, is_dock);
    return (Model){
        .name = name,
        .line = line,
        .is_oled = has_oled_panel(bare),
        .is_dock = is_dock,
        .is_self_calibrating = calibrates_itself(name),
        .counts_minutes = model_is(name, "pa32qcv"),
        .traits = traits_of(bare, line, is_dock),
    };
}

const char *product_line_name(ProductLine line) {
    static const char *const NAMES[] = {
        [LINE_GAMING] = "Gaming", [LINE_MAINSTREAM] = "MainStream", [LINE_PORTABLE] = "Portable",
        [LINE_PROART] = "ProArt", [LINE_UNKNOWN] = "Unknown",
    };
    return NAMES[line];
}
