#include "ddc_parts.h"
#include "base/text.h"
#include "base/utf8.h"
#include <stdlib.h>
#include <string.h>

int bus_number(const char *name) {
    if (!str_starts(name, "i2c-")) return NO_BUS;
    const char *digits = name + 4;
    size_t len = strlen(digits);
    if (!len || len > 9 || strspn(digits, "0123456789") != len) return NO_BUS;
    return atoi(digits);
}

bool is_internal_panel(const char *connector) {
    return str_startsi(connector, "edp") || str_startsi(connector, "dsi")
           || str_startsi(connector, "lvds");
}

static bool contains_any(const char *name, const char *const *words, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (str_findi(name, words[i])) return true;
    return false;
}
bool is_gpu_adapter(const char *name) {
    static const char *const never[] = {"smbus", "i801", "piix4", "designware", "synopsys", "spd"};
    static const char *const gpu[] = {"nvidia",  "amdgpu", "radeon", "i915", "gmbus",
                                      "nouveau", "aux",    "dpmst",  "dpddc"};
    return !contains_any(name, never, COUNT(never)) && contains_any(name, gpu, COUNT(gpu));
}

// ---- choosing buses

static Probe *find_probe(Probe *list, size_t count, int bus) {
    for (size_t i = 0; i < count; i++)
        if (list[i].bus == bus) return &list[i];
    return NULL;
}
// A connector's plain DDC bus must not be probed a second time through its adapter name, nor an
// internal panel's at all.
static bool is_claimed(const Connector *connectors, size_t count, int bus) {
    for (const Connector *c = connectors; c < connectors + count; c++)
        if (c->ddc_bus == bus || (c->aux_bus == bus && is_internal_panel(c->name))) return true;
    return false;
}
static int by_bus(const void *a, const void *b) {
    return ((const Probe *)a)->bus - ((const Probe *)b)->bus;
}

Probe *choose_buses(Arena *a, const Connector *connectors, size_t connector_count,
                    const Adapter *adapters, size_t adapter_count, size_t *count) {
    Probe *out = NEW_ARRAY(a, Probe, connector_count + adapter_count);
    size_t n = 0;
    for (const Connector *c = connectors; c < connectors + connector_count; c++) {
        int bus = connector_bus(c);
        if (bus == NO_BUS || is_internal_panel(c->name)) continue;
        Probe *same = find_probe(out, n, bus);
        *(same ? same : &out[n++]) = (Probe){bus, c};
    }
    for (const Adapter *ad = adapters; ad < adapters + adapter_count; ad++) {
        if (find_probe(out, n, ad->bus) || is_claimed(connectors, connector_count, ad->bus)
            || !is_gpu_adapter(ad->name))
            continue;
        out[n++] = (Probe){ad->bus, NULL};
    }
    if (n) qsort(out, n, sizeof *out, by_bus);
    *count = n;
    return out;
}

// ---- capabilities

char *caps_text(Arena *a, u8 *raw, size_t len, bool trim_spaces) {
    while (len && (!raw[len - 1] || (trim_spaces && raw[len - 1] == ' ')))
        len--;
    for (size_t i = 0; i < len; i++)
        if (!raw[i]) raw[i] = 0xFF; // not valid UTF-8, so it becomes U+FFFD below
    return utf8_clean(a, raw, len);
}
