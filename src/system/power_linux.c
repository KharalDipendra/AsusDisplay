#include "power.h"
#include "base/file.h"
#include "base/number.h"
#include "base/text.h"

// One file of a power supply. False when it is missing or not a number.
static bool read_value(Arena *a, const char *supply, const char *file, i64 *out) {
    const char *text = read_text(a, path_join(a, supply, file));
    return text && parse_number(text, out);
}

PowerSource power_source(void) {
    static const char SUPPLIES[] = "/sys/class/power_supply";
    bool has_mains = false, is_plugged_in = false;
    PowerSource source = {0};
    Arena t = {0};
    StrList names = list_dir(&t, SUPPLIES);
    for (size_t i = 0; i < names.len; i++) {
        const char *supply = path_join(&t, SUPPLIES, names.at[i]);
        const char *kind = read_text(&t, path_join(&t, supply, "type"));
        i64 value;
        if (!kind) continue;
        if (str_starts(kind, "Mains") && read_text(&t, path_join(&t, supply, "online"))) {
            has_mains = true;
            is_plugged_in |= read_value(&t, supply, "online", &value) && value == 1;
        } else if (str_starts(kind, "Battery") && !source.has_battery) {
            source.has_battery = read_value(&t, supply, "capacity", &value) && value >= 0
                                 && value <= UINT8_MAX;
            if (source.has_battery) source.percent = (u8)MIN(value, 100);
        }
    }
    arena_release(&t);
    // Some systems do not list the mains. Nothing is held back on those.
    source.on_battery = source.has_battery && has_mains && !is_plugged_in;
    return source;
}
