// The dial. A command does the same to every dial that is plugged in.
#include "commands.h"
#include "output.h"
#include "base/console.h"
#include "base/text.h"
#include "gadgets/dial.h"

enum { MAX_DIALS = 8 };
typedef struct {
    Hid at[MAX_DIALS];
    size_t count;
} Dials;

static bool show_status(Arena *a, const Command *c, Dials *dials, Err *err) {
    DialInfo infos[MAX_DIALS] = {0};
    Json *list = json_array(a);
    for (size_t i = 0; i < dials->count; i++) {
        if (!dial_info(&dials->at[i], &infos[i], err)) return false;
        json_add(list, dial_info_json(a, &dials->at[i], &infos[i]));
    }
    for (size_t i = 0; i < dials->count && !c->json; i++) {
        const DialInfo *d = &infos[i];
        out_fmt("%s · mode: %s · vibration: %s · FW: %s · UUID: %s\n", dials->at[i].path,
                dial_mode_label(d->mode), on_off(d->vibration), d->has_firmware ? d->firmware : "-",
                d->has_uuid ? d->uuid : "-");
    }
    print_result(a, c, list, NULL);
    return true;
}

static bool set_mode(Arena *a, const Command *c, Dials *dials, Err *err) {
    DialMode mode;
    if (!dial_mode_parse(c->dial_mode.mode, &mode))
        return fail(err, "mode is ms, asus, osd (calicontrol), or calibration");
    for (size_t i = 0; i < dials->count; i++)
        if (!dial_set_mode(&dials->at[i], mode, err)) return false;
    print_result(a, c, object_with(a, "mode", json_new_str(a, dial_mode_name(mode))),
                 str_fmt(a, "dial mode set to %s", dial_mode_label(mode)));
    return true;
}

static bool set_vibration(Arena *a, const Command *c, Dials *dials, Err *err) {
    bool on;
    if (!parse_on_off(c->dial_vibration.state, &on, err)) return false;
    for (size_t i = 0; i < dials->count; i++)
        if (!dial_set_vibration(&dials->at[i], on, err)) return false;
    print_result(a, c, object_with(a, "vibration", json_new_bool(a, on)),
                 on ? "dial vibration enabled" : "dial vibration disabled");
    return true;
}

static bool run(Arena *a, const Command *c, Dials *dials, Err *err) {
    switch (c->id) {
    case CMD_DIAL_MODE: return set_mode(a, c, dials, err);
    case CMD_DIAL_VIBRATION: return set_vibration(a, c, dials, err);
    default: return show_status(a, c, dials, err);
    }
}

bool use_dials(Arena *a, const Command *c, Err *err) {
    Dials dials;
    dials.count = dial_find(dials.at, MAX_DIALS);
    if (!dials.count && c->id == CMD_DIAL_STATUS && c->json) {
        print_json(a, json_array(a));
        return true;
    }
    if (!dials.count) return fail(err, "no CaliContrO MCA02 dial found (USB 0b05:1ce0)");
    bool ok = run(a, c, &dials, err);
    for (size_t i = 0; i < dials.count; i++)
        hid_close(&dials.at[i]);
    return ok;
}
