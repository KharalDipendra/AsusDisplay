#include "i2c_buses.h"
#include "base/text.h"
#include <stdlib.h>
#include <string.h>

// ---- names

int bus_number(const char *name) {
    enum { MAX_DIGITS = 9 }; // always fits an int
    if (!str_starts(name, "i2c-")) return NO_BUS;
    const char *digits = name + strlen("i2c-");
    size_t len = strlen(digits);
    if (!len || len > MAX_DIGITS || strspn(digits, "0123456789") != len) return NO_BUS;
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
    static const char *const NEVER[] = {"smbus", "i801", "piix4", "designware", "synopsys", "spd"};
    static const char *const GPU[] = {"nvidia",  "amdgpu", "radeon", "i915", "gmbus",
                                      "nouveau", "aux",    "dpmst",  "dpddc"};
    return !contains_any(name, NEVER, COUNT(NEVER)) && contains_any(name, GPU, COUNT(GPU));
}

int connector_bus(const Connector *c) {
    return c->aux_bus != NO_BUS ? c->aux_bus : c->ddc_bus;
}

// ---- choosing

static Probe *find_probe(Probe *list, size_t count, int bus) {
    for (size_t i = 0; i < count; i++)
        if (list[i].bus == bus) return &list[i];
    return NULL;
}

// A connector's plain DDC bus must not be probed a second time through its adapter name, nor an
// internal panel's at all.
static bool belongs_to_connector(const I2cBuses *buses, int bus) {
    for (size_t i = 0; i < buses->connector_count; i++) {
        const Connector *c = &buses->connectors[i];
        if (c->ddc_bus == bus || (c->aux_bus == bus && is_internal_panel(c->name))) return true;
    }
    return false;
}

static int by_bus(const void *a, const void *b) {
    return ((const Probe *)a)->bus - ((const Probe *)b)->bus;
}

Probe *choose_buses(Arena *a, const I2cBuses *buses, size_t *count) {
    Probe *out = NEW_ARRAY(a, Probe, buses->connector_count + buses->adapter_count);
    size_t n = 0;
    for (size_t i = 0; i < buses->connector_count; i++) {
        const Connector *c = &buses->connectors[i];
        int bus = connector_bus(c);
        if (bus == NO_BUS || is_internal_panel(c->name)) continue;
        Probe *same = find_probe(out, n, bus);
        if (!same) same = &out[n++];
        *same = (Probe){bus, c};
    }
    for (size_t i = 0; i < buses->adapter_count; i++) {
        const Adapter *adapter = &buses->adapters[i];
        if (!is_gpu_adapter(adapter->name) || find_probe(out, n, adapter->bus)
            || belongs_to_connector(buses, adapter->bus))
            continue;
        out[n++] = (Probe){adapter->bus, NULL};
    }
    if (n) qsort(out, n, sizeof *out, by_bus);
    *count = n;
    return out;
}
