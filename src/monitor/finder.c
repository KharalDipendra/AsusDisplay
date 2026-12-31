#include "finder.h"
#include "codes.h"
#include "base/number.h"
#include "base/text.h"
#include <stdlib.h>
#include <string.h>

// ---- finding

// A ZenScreen Duo shows up as two monitors, one for each of its screens, but both answer for the
// same settings.
static bool is_half_of_duo(Monitor *m) {
    enum { TWO_SCREENS = 2, SAME_ON_BOTH = 0x0205 };
    Vcp layout;
    if (!str_findi(m->model.name, "MQ149CD")) return false;
    if (!monitor_read_code(m, VCP_DUO_LAYOUT, &layout, NULL)) return false;
    return layout.current >> 8 == TWO_SCREENS && layout.current != SAME_ON_BOTH
           && (layout.current & 0xFF) != VCP_NOT_NOW;
}

static int asus_first_then_id(const void *a, const void *b) {
    const Monitor *x = a, *y = b;
    if (x->is_asus != y->is_asus) return y->is_asus - x->is_asus;
    return str_cmpi(x->id, y->id);
}

Monitor *monitors_find(Arena *a, const DdcOptions *options, size_t *count) {
    size_t display_count;
    const Display *displays = ddc_find(a, options, &display_count);
    Monitor *monitors = NEW_ARRAY(a, Monitor, display_count + 1);
    bool has_duo = false;
    *count = 0;
    for (size_t i = 0; i < display_count; i++) {
        Monitor *m = &monitors[*count];
        monitor_open(m, &displays[i]);
        m->keep_caps = !options->no_cache;
        bool is_half = is_half_of_duo(m);
        if (is_half && has_duo) {
            monitor_close(m);
            continue;
        }
        has_duo |= is_half;
        ++*count;
    }
    qsort(monitors, *count, sizeof *monitors, asus_first_then_id);
    return monitors;
}

void monitors_close(Monitor *monitors, size_t count) {
    for (size_t i = 0; i < count; i++)
        monitor_close(&monitors[i]);
}

// ---- selecting

static bool is_called(const Monitor *m, const char *name) {
    return str_findi(m->model.name, name) || str_eqi(m->id, name) || str_eqi(m->connector, name)
           || (m->edid.has_serial && str_eqi(m->edid.serial, name));
}

bool monitors_select(Arena *a, const Monitor *monitors, size_t count, const char *wanted,
                     size_t **picked, size_t *picked_count, Err *err) {
    size_t *list = *picked = NEW_ARRAY(a, size_t, count + 1), found = 0;
    *picked_count = 0;
    if (!count) return fail(err, "no DDC/CI monitors found");
    const char *name = wanted ? str_trim(a, wanted) : "0";
    if (!*name) return fail(err, "monitor selector cannot be empty");

    i64 index;
    if (strspn(name, "0123456789") == strlen(name) && parse_number(name, &index)) {
        if ((u64)index >= count) return fail(err, "no monitor %lld, see 'list'", (long long)index);
        list[found++] = (size_t)index;
    } else {
        for (size_t i = 0; i < count; i++)
            if (str_eqi(name, "all") || is_called(&monitors[i], name)) list[found++] = i;
    }
    *picked_count = found;
    return found || fail(err, "no monitor matches '%s', see 'list'", name);
}
