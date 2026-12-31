// The parts of the DDC transport that touch no hardware. Only ddc_linux.c, ddc_windows.c and the
// tests need them.
#pragma once
#include "ddc.h"
#include "base/arena.h"

enum { NO_BUS = -1 };

// A video output with something plugged in, from /sys/class/drm. On DisplayPort the AUX channel is
// an I2C bus of its own.
typedef struct {
    const char *name;
    int aux_bus, ddc_bus;
    Edid edid;
    bool has_edid;
} Connector;
typedef struct {
    int bus;
    const char *name;
} Adapter; // from /sys/class/i2c-dev
typedef struct {
    int bus;
    const Connector *connector;
} Probe; // connector is NULL when only the adapter's name spoke for it

// The one that leads to the monitor.
static inline int connector_bus(const Connector *c) {
    return c->aux_bus != NO_BUS ? c->aux_bus : c->ddc_bus;
}
int bus_number(const char *name);              // 5 for "i2c-5", otherwise NO_BUS
bool is_internal_panel(const char *connector); // laptop screens do not speak DDC/CI
bool is_gpu_adapter(
    const char *name); // false for the memory and mainboard buses, which must never be written to
// The buses worth talking to, each once, in ascending order.
Probe *choose_buses(Arena *a, const Connector *connectors, size_t connector_count,
                    const Adapter *adapters, size_t adapter_count, size_t *count);

// Capabilities as text: without the padding at the end, and with stray NUL bytes in the middle made
// visible so none of it is lost.
char *caps_text(Arena *a, u8 *raw, size_t len, bool trim_spaces);
