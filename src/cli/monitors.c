// Running a command on the monitors the user means.
#include "commands.h"
#include "output.h"
#include "base/console.h"
#include "monitor/finder.h"

static bool no_monitors(Arena *a, Err *err) {
#ifdef _WIN32
    const char *usual = "check the monitor supports DDC/CI and it's enabled in the OSD";
#else
    const char *usual = "Load i2c-dev and install the udev rule (see README), or retry with -v";
#endif
    const char *hint = ddc_hint(a);
    return fail(err, "no DDC/CI monitors found. %s", hint ? hint : usual);
}

Monitor *open_monitors(Arena *a, const Command *c, size_t *count, Err *err) {
    Monitor *monitors = monitors_find(a, &c->ddc, count);
    if (*count) return monitors;
    no_monitors(a, err);
    return NULL;
}

static bool on_selected(Arena *a, const Command *c, Monitor *monitors, size_t count, OnMonitor *act,
                        Err *err) {
    size_t *picked, picked_count;
    if (!monitors_select(a, monitors, count, c->display, &picked, &picked_count, err)) return false;
    Json *results = json_array(a);
    for (size_t i = 0; i < picked_count; i++) {
        Monitor *m = &monitors[picked[i]];
        Json *result = NULL;
        if (!c->json && picked_count > 1) out_fmt("== %s (%s)\n", m->model.name, m->id);
        if (!act(a, m, c, &result, err)) return false;
        if (result) json_add(results, result);
        // The next monitor may take seconds.
        out_flush();
    }
    if (c->json && results->count) print_one_or_all(a, results);
    return true;
}

bool on_monitors(Arena *a, const Command *c, OnMonitor *act, Err *err) {
    size_t count;
    Monitor *monitors = open_monitors(a, c, &count, err);
    if (!monitors) return false;
    bool ok = on_selected(a, c, monitors, count, act, err);
    monitors_close(monitors, count);
    return ok;
}
