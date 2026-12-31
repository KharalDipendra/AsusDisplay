#include "i2c_buses.h"
#include "base/console.h"
#include "base/file.h"
#include "base/text.h"
#include <string.h>
#include <unistd.h>

static const char CONNECTORS[] = "/sys/class/drm", ADAPTERS[] = "/sys/class/i2c-dev";

// ---- connectors

// The AUX channel's bus is a folder inside the connector's own.
static int aux_bus_of(Arena *a, const char *dir) {
    StrList names = list_dir(a, dir);
    for (size_t i = 0; i < names.len; i++) {
        int bus = bus_number(names.at[i]);
        if (bus != NO_BUS) return bus;
    }
    return NO_BUS;
}
// The plain DDC bus is a link to the adapter's folder.
static int ddc_bus_of(Arena *a, const char *dir) {
    char target[256];
    ssize_t len = readlink(path_join(a, dir, "ddc"), target, sizeof target - 1);
    if (len < 0) return NO_BUS;
    target[len] = 0;
    return bus_number(path_name(target));
}
static bool sysfs_edid(Arena *a, const char *dir, Edid *out) {
    Bytes data;
    return read_bytes(a, path_join(a, dir, "edid"), &data, NULL)
           && edid_parse(data.ptr, data.len, out);
}
static bool is_connected(Arena *a, const char *dir) {
    const char *status = read_text(a, path_join(a, dir, "status"));
    return status && str_eq(str_trim(a, status), "connected");
}

static void report_connector(const char *entry, const Connector *c) {
    int bus = connector_bus(c);
    if (is_internal_panel(c->name))
        err_fmt("%s: internal panel, skipping\n", entry);
    else if (bus != NO_BUS)
        err_fmt("%s: i2c-%d\n", entry, bus);
    else
        err_fmt("%s: connected, but no I2C bus\n", entry);
}

static void find_connectors(Arena *a, I2cBuses *out, bool verbose) {
    StrList entries = list_dir(a, CONNECTORS);
    out->connectors = NEW_ARRAY(a, Connector, entries.len);
    for (size_t i = 0; i < entries.len; i++) {
        const char *entry = entries.at[i], *dash = strchr(entry, '-'); // "card1-DP-1"
        if (!dash || !str_starts(entry, "card")) continue;
        const char *dir = path_join(a, CONNECTORS, entry);
        if (!is_connected(a, dir)) continue;
        Connector *c = &out->connectors[out->connector_count++];
        *c = (Connector){
            .name = dash + 1,
            .aux_bus = aux_bus_of(a, dir),
            .ddc_bus = ddc_bus_of(a, dir),
        };
        c->has_edid = !is_internal_panel(c->name) && sysfs_edid(a, dir, &c->edid);
        if (verbose) report_connector(entry, c);
    }
}

// ---- adapters

static void find_adapters(Arena *a, I2cBuses *out) {
    StrList entries = list_dir(a, ADAPTERS);
    out->adapters = NEW_ARRAY(a, Adapter, entries.len);
    for (size_t i = 0; i < entries.len; i++) {
        int bus = bus_number(entries.at[i]);
        if (bus == NO_BUS) continue;
        const char *name = read_text(a, str_fmt(a, "%s/%s/name", ADAPTERS, entries.at[i]));
        out->adapters[out->adapter_count++] = (Adapter){bus, name ? str_trim(a, name) : ""};
    }
}

I2cBuses find_i2c_buses(Arena *a, bool verbose) {
    I2cBuses out = {0};
    find_connectors(a, &out, verbose);
    find_adapters(a, &out);
    return out;
}
