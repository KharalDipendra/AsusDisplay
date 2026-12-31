// Writing a setting, and reading back what else that changed in the monitor.
#include "worker_parts.h"
#include "base/clock.h"
#include "base/error.h"
#include "base/number.h"
#include "base/text.h"

// ---- reading back what a write changed

// Settings the monitor changes together. After writing one of `written`, all of `changed` are read
// again.
static const Link LINKS[] = {
    {{"color-temp"}, {"color-temp", "red", "green", "blue"}},
    {{"blue-light"}, {"blue-light", "brightness", "blue"}}, // the filter lowers both
    {{"elmb", "vrr"}, {"elmb", "vrr"}},                     // they switch each other off
};
// Old monitors: one GamePlus item can switch another off, and the crosshair moves the limits of its
// position.
static const Link OLD_GAMEPLUS = {
    {"crosshair", "timer", "fps-counter"},
    {"crosshair", "timer", "fps-counter", "crosshair-x", "crosshair-y", "timer-x", "timer-y"},
};

const Link *link_of(const char *key) {
    for (size_t i = 0; i < COUNT(LINKS); i++)
        if (in_list(key, LINKS[i].written, COUNT(LINKS[i].written))) return &LINKS[i];
    return NULL;
}

// Which part of the settings to read again.
typedef enum { PART_LINK, PART_CODE, PART_PICTURE, PART_BEYOND_PICTURE, PART_ALL_PICTURE } PartKind;
typedef struct {
    PartKind kind;
    const Link *link;
    u8 code;
} Part;

static bool in_part(const Feature *f, const Part *p) {
    if (f->kind == KIND_ACTION) return false;
    switch (p->kind) {
    case PART_LINK: return in_list(f->key, p->link->changed, COUNT(p->link->changed));
    case PART_CODE: return f->code == p->code;
    case PART_PICTURE: return str_eq(f->group, "Picture");
    case PART_BEYOND_PICTURE: return is_any(f->group, "Color", "HDR", "Gaming", NULL);
    case PART_ALL_PICTURE:
        return str_eq(f->key, "mode")
               || is_any(f->group, "Picture", "Color", "HDR", "Gaming", NULL);
    }
    return false;
}

// Stops early, returning false, when a command is waiting that makes these values pointless.
static bool reload_part(Worker *w, size_t index, Part part, ReadCache *cache, bool interruptible) {
    Monitor *m = worker_monitor(w, index);
    if (!m) return false;
    WorkerEvent e = monitor_event(WE_FEATURES, index);
    FeatureState *list = e.data = NEW_ARRAY(&e.arena, FeatureState, MAX_FEATURES);
    e.on = true;
    FeatureList defs;
    size_t def_count = monitor_features(m, false, defs);
    bool os_hdr = os_sends_hdr(w, m);
    ModeName mode = mode_name(m, cache);
    for (size_t i = 0; i < def_count; i++) {
        if (!in_part(defs[i], &part)) continue;
        if (interruptible && commands_interrupt(index)) {
            arena_release(&e.arena);
            return false;
        }
        if (interruptible && commands_have_write(index, defs[i]->key)) continue;
        read_state(m, defs[i], cache, os_hdr, mode.text, &list[e.count]);
        if (list[e.count].supported) e.count++;
    }
    if (e.count)
        worker_emit(w, e);
    else
        arena_release(&e.arena);
    return true;
}

static bool mode_is(const Feature *f, const Reading *r, const char *input) {
    i64 number;
    if (r->selected && str_eqi(r->selected, input)) return true;
    if (str_eqi(input, "srgb") && str_eq(r->selected, "srgb-cal")) return true;
    return parse_number(input, &number) && number >= 0 && number <= UINT16_MAX
           && (r->current & f->mask) == (number & f->mask);
}

// The monitor takes a moment to switch, and until then it reports the old mode with the old values.
static bool wait_for_mode(Worker *w, size_t index, const Feature *f, const char *input,
                          ReadCache *cache, bool interruptible) {
    enum { ATTEMPTS = 7, PAUSE_MS = 100 };
    for (int attempt = 1;; attempt++) {
        if (interruptible && commands_interrupt(index)) return false;
        Reading r;
        cache->state[f->code] = 0;
        if (monitor_read(worker_monitor(w, index), f, cache, &r, NULL) && mode_is(f, &r, input))
            return true;
        if (attempt == ATTEMPTS) return true;
        sleep_ms(PAUSE_MS);
    }
}

static bool elmb_was_refused(Monitor *m, const char *input, ReadCache *cache) {
    bool wanted;
    Reading r;
    const Feature *elmb = monitor_feature(m, "elmb");
    return elmb && parse_bool(input, &wanted) && wanted && monitor_read(m, elmb, cache, &r, NULL)
           && str_eq(r.selected, "off");
}

static bool has_old_gameplus(Monitor *m, const Feature *f) {
    return in_list(f->key, OLD_GAMEPLUS.written, COUNT(OLD_GAMEPLUS.written))
           && monitor_old_layout(m);
}

// `f` was just set to `input`. Sliders are only read back when `reload_slider` is set: the app
// shows them right already.
static void refresh_after_write(Worker *w, size_t index, const Feature *f, const char *input,
                                bool reload_slider, bool interruptible) {
    enum { SETTLE_MS = 300 };
    Monitor *m = worker_monitor(w, index);
    if (!m) return;
    Arena t = {0};
    ReadCache cache = {.arena = &t};
    const Link *link = link_of(f->key);
    if (str_eq(f->key, "color-space")) {
        bool outdated = interruptible && commands_interrupt(index);
        if (!outdated)
            reload_part(w, index, (Part){.kind = PART_ALL_PICTURE}, &cache, interruptible);
    } else if (str_eq(f->key, "mode")) {
        if (wait_for_mode(w, index, f, input, &cache, interruptible)
            && reload_part(w, index, (Part){.kind = PART_PICTURE}, &cache, interruptible)) {
            reload_part(w, index, (Part){.kind = PART_BEYOND_PICTURE}, &cache, interruptible);
        }
    } else if (str_eq(f->key, "reset")) {
        sleep_ms(m->skip_sleeps ? 0 : SETTLE_MS);
        worker_load(w, index);
    } else if (link) {
        bool refused = str_eq(f->key, "elmb") && elmb_was_refused(m, input, &cache);
        reload_part(w, index, (Part){.kind = PART_LINK, .link = link}, &cache, interruptible);
        if (refused) {
            worker_message(
                w, true,
                "The monitor didn't turn ELMB on. It requires a supported fixed refresh rate "
                "(e.g. 120 Hz on OLEDs) and HDR off.");
        }
    } else if (has_old_gameplus(m, f)) {
        sleep_ms(m->skip_sleeps ? 0 : SETTLE_MS);
        reload_part(w, index, (Part){.kind = PART_LINK, .link = &OLD_GAMEPLUS}, &cache,
                    interruptible);
    } else if (f->kind == KIND_ACTION || (f->kind == KIND_CONTINUOUS && !reload_slider)) {
        // Nothing to read back.
    } else if (f->packed) {
        reload_part(w, index, (Part){.kind = PART_CODE, .code = f->code}, &cache, interruptible);
    } else {
        worker_reload_feature(w, index, f->key);
    }
    arena_release(&t);
}

// ---- writing

static void emit_write_done(Worker *w, size_t index, const char *key) {
    WorkerEvent e = monitor_event(WE_WRITE_DONE, index);
    copy_text(e.key, sizeof e.key, key);
    worker_emit(w, e);
}

// Sliders whose text the app cannot work out itself: nits, or a scale of 0 to 100 on top of fewer
// steps.
static bool has_scaled_text(Monitor *m, const Feature *f) {
    if (f->kind != KIND_CONTINUOUS) return false;
    if (f->code == VCP_BRIGHTNESS && (m->line == LINE_PROART || m->is_dock)) return true;
    return display_scale(f, m->line, monitor_new_table(m), 100) > 1;
}

static void remember_pip_mode(Worker *w, const Feature *f, const char *input) {
    i64 number;
    for (size_t i = 0; i < f->choice_count; i++) {
        if (!str_eqi(f->choices[i].name, input)) continue;
        if (f->choices[i].raw) w->last_pip_mode = f->choices[i].raw;
        return;
    }
    if (parse_number(input, &number) && number > 0 && number <= UINT16_MAX)
        w->last_pip_mode = (u16)number;
}

// How to write: `force` goes ahead with settings that need it, `reload_slider` reads sliders back
// too, and `interruptible` allows to stop reading back when newer commands wait.
typedef struct {
    bool force, reload_slider, interruptible;
} WriteMode;

static bool write_one(Worker *w, size_t index, const char *key, const char *input, WriteMode how) {
    Monitor *m = worker_monitor(w, index);
    if (!m) return false;
    const Feature *found = monitor_feature(m, key);
    if (!found) {
        emit_write_done(w, index, key);
        return false;
    }
    Feature f = *found;
    Err err;
    if (!monitor_write(m, found, input, how.force, &err)) {
        if (worker_reload_feature(w, index, f.key)) {
            worker_message(w, true, "Couldn't change %s: %s", f.label, err.msg);
        } else {
            worker_message(w, true, "Lost connection to %s. Looking for monitors again…", m->model);
            worker_recover(w, index);
        }
        emit_write_done(w, index, key);
        return false;
    }
    if (str_eq(f.key, "pip-mode")) remember_pip_mode(w, &f, input);
    refresh_after_write(w, index, &f, input, how.reload_slider || has_scaled_text(m, &f),
                        how.interruptible);
    emit_write_done(w, index, key);
    return true;
}

// Other monitors of the same model that copy picture changes, as a bit mask.
static u64 linked_monitors(Worker *w, size_t index, const char *key) {
    static const char *const COPIED[] = {
        "mode",       "color-space", "brightness",  "contrast",      "sharpness",
        "saturation", "hue",         "color-temp",  "red",           "green",
        "blue",       "gamma",       "blue-light",  "shadow-boost",  "dynamic-dimming",
        "ascr",       "od",          "offset-red",  "offset-green",  "offset-blue",
        "signal",     "backlight",   "input-range", "rest-reminder", "reset",
    };
    Monitor *m = worker_monitor(w, index);
    if (!m || !w->settings.mode_sync || !in_list(key, COPIED, COUNT(COPIED))) return 0;
    u64 linked = 0;
    for (size_t i = 0; i < w->monitor_count && i < 64; i++) {
        if (i != index && str_eqi(w->monitors[i].m->model, m->model)) linked |= 1ull << i;
    }
    return linked;
}

static bool write_linked(Worker *w, size_t index, const char *key, const char *input,
                         WriteMode how) {
    if (!write_one(w, index, key, input, how)) return false;
    // The app moved only the slider of the monitor it shows, so the others are read back.
    const WriteMode others = {.force = how.force, .reload_slider = true};
    u64 linked = linked_monitors(w, index, key);
    for (size_t i = 0; i < 64; i++)
        if (linked >> i & 1) write_one(w, i, key, input, others);
    return true;
}

void worker_write(Worker *w, size_t index, const char *key, const char *input, bool force,
                  bool interruptible) {
    write_linked(w, index, key, input, (WriteMode){.force = force, .interruptible = interruptible});
}

// Toggles that share the code 0xFD and wait one after the other become a single write.
typedef struct {
    u16 bits[16];
    bool on[16];
    char keys[16][32];
    size_t count;
} ToggleBatch;

static bool batch_add(ToggleBatch *b, Monitor *m, const Command *c) {
    bool on;
    if (b->count == COUNT(b->bits) || c->force || !parse_bool(c->input, &on)) return false;
    const Feature *f = monitor_feature(m, c->key);
    if (!f || f->kind != KIND_TOGGLE || f->force || f->code != VCP_TOGGLES || !f->bit) return false;
    b->bits[b->count] = f->bit;
    b->on[b->count] = on;
    copy_text(b->keys[b->count++], sizeof b->keys[0], c->key);
    return true;
}

static void reload_batch(Worker *w, size_t index, const ToggleBatch *b) {
    Monitor *m = worker_monitor(w, index);
    WorkerEvent e = monitor_event(WE_FEATURES, index);
    FeatureState *list = e.data = NEW_ARRAY(&e.arena, FeatureState, b->count + 1);
    ReadCache cache = {.arena = &e.arena};
    e.on = true;
    bool os_hdr = os_sends_hdr(w, m), vrr = false;
    for (size_t i = 0; i < b->count; i++) {
        read_state(m, monitor_feature(m, b->keys[i]), &cache, os_hdr, NULL, &list[e.count]);
        if (list[e.count].supported) e.count++;
        vrr |= str_eq(b->keys[i], "vrr");
    }
    const Feature *elmb = vrr ? monitor_feature(m, "elmb") : NULL;
    if (elmb && !monitor_unsupported(m, elmb, &e.arena)) {
        read_state(m, elmb, &cache, os_hdr, NULL, &list[e.count]);
        if (list[e.count].supported) e.count++;
    }
    if (e.count)
        worker_emit(w, e);
    else
        arena_release(&e.arena);
}

bool worker_write_batch(Worker *w, const Command *first) {
    Monitor *m = worker_monitor(w, first->monitor);
    ToggleBatch b = {.count = 0};
    Command next;
    if (!m || !batch_add(&b, m, first)) return false;
    while (commands_peek(&next) && next.kind == CMD_WRITE && !next.keep
           && next.monitor == first->monitor) {
        if (!batch_add(&b, m, &next)) break;
        if (!commands_pop_if(next.seq, &next)) { // replaced by a newer one in the meantime
            b.count--;
            break;
        }
        w->seq = next.seq;
        command_release(&next);
    }
    if (b.count == 1) return false;
    Err err;
    if (monitor_write_toggles(m, b.bits, b.on, b.count, &err)) {
        reload_batch(w, first->monitor, &b);
    } else {
        worker_message(w, true, "Couldn't update toggles: %s", err.msg);
        worker_recover(w, first->monitor);
    }
    for (size_t i = 0; i < b.count; i++)
        emit_write_done(w, first->monitor, b.keys[i]);
    return true;
}

bool worker_write_and_keep(Worker *w, size_t index, const char *key, const char *input,
                           bool force) {
    u64 linked = linked_monitors(w, index, key);
    if (!write_linked(w, index, key, input, (WriteMode){.force = force, .reload_slider = true}))
        return false;
    worker_keep_written(w, index, key);
    for (size_t i = 0; i < 64; i++)
        if (linked >> i & 1) worker_keep_written(w, i, key);
    return true;
}

void worker_after_cli_write(Worker *w, size_t index, const char *key, const char *input) {
    Monitor *m = worker_monitor(w, index);
    const Feature *found = m ? monitor_feature(m, key) : NULL;
    if (!found) return;
    Feature f = *found;
    refresh_after_write(w, index, &f, input, true, false);
    worker_keep_written(w, index, f.key);
}
