// Which I2C buses lead to a monitor (Linux). A wrong choice is dangerous: memory modules and
// mainboard sensors sit on buses that look the same, and must never be written to.
#pragma once
#include "edid.h"
#include "base/arena.h"

enum { NO_BUS = -1 };

// A video output with something plugged in, from /sys/class/drm. On DisplayPort the AUX channel is
// an I2C bus of its own.
typedef struct {
    const char *name; // "DP-1"
    int aux_bus, ddc_bus;
    Edid edid;
    bool has_edid;
} Connector;
// An I2C bus the system offers, from /sys/class/i2c-dev.
typedef struct {
    int bus;
    const char *name;
} Adapter;
typedef struct {
    Connector *connectors;
    Adapter *adapters;
    size_t connector_count, adapter_count;
} I2cBuses;

// A bus worth talking to. The connector is NULL when only the adapter's name spoke for it.
typedef struct {
    int bus;
    const Connector *connector;
} Probe;

// Reads what the system knows (i2c_buses_linux.c). `verbose` lists the connectors on stderr.
I2cBuses find_i2c_buses(Arena *a, bool verbose);
// The buses to talk to, each once, in ascending order. Internal panels are left out.
Probe *choose_buses(Arena *a, const I2cBuses *buses, size_t *count);

// The connector's bus that leads to the monitor, or NO_BUS.
int connector_bus(const Connector *c);
// 5 for "i2c-5", otherwise NO_BUS.
int bus_number(const char *name);
// Laptop screens do not speak DDC/CI.
bool is_internal_panel(const char *connector);
bool is_gpu_adapter(const char *name);
