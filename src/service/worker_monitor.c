// The worker's half of a monitor: finding it and reading its settings.
#include "worker_parts.h"
#include "base/error.h"
#include "base/text.h"
#include <stdarg.h>
#include <stdio.h>

bool is_any(const char *s, ...) {
    va_list args;
    va_start(args, s);
    bool found = false;
    for (const char *word; !found && (word = va_arg(args, const char *));)
        found = str_eq(s, word);
    va_end(args);
    return found;
}

bool in_list(const char *s, const char *const *list, size_t count) {
    for (size_t i = 0; i < count && list[i]; i++)
        if (str_eq(s, list[i])) return true;
    return false;
}

Monitor *worker_monitor(Worker *w, size_t index) {
    return index < w->monitor_count ? w->monitors[index].m : NULL;
}

// ---- finding monitors

static MonitorNote *note_for(Worker *w, const char *id) {
    for (MonitorNote *n = w->notes; n; n = n->next)
        if (str_eq(n->id, id)) return n;
    MonitorNote *n = NEW(&w->arena, MonitorNote);
    *n = (MonitorNote){.next = w->notes, .id = str_dup(&w->arena, id), .degrees = -1};
    return w->notes = n;
}

static void emit_monitors(Worker *w) {
    WorkerEvent e = {.kind = WE_MONITORS, .count = w->monitor_count};
    MonitorInfo *list = NEW_ARRAY(&e.arena, MonitorInfo, w->monitor_count);
    for (size_t i = 0; i < w->monitor_count; i++) {
        const Monitor *m = w->monitors[i].m;
        list[i] = (MonitorInfo){
            .id = str_dup(&e.arena, m->id),
            .model = str_dup(&e.arena, m->model),
            .connector = str_dup(&e.arena, m->connector ? m->connector : ""),
            .serial = m->has_edid && m->edid.has_serial ? str_dup(&e.arena, m->edid.serial) : NULL,
            .line = m->line,
            .is_oled = m->is_oled,
            .is_dock = m->is_dock,
            .is_self_calibrating = m->is_self_calibrating,
        };
    }
    e.data = list;
    if (!w->monitor_count) e.text = ddc_hint(&e.arena);
    worker_emit(w, e);
}

static void drop_monitors(Worker *w) {
    if (w->monitor_count) monitors_close(w->found, w->monitor_count);
    arena_release(&w->monitors_arena);
    w->found = NULL;
    w->monitors = NULL;
    w->monitor_count = 0;
}

// Replaces the list and takes over the arena that it is in.
static void use_monitors(Worker *w, Arena *arena, Monitor *found, size_t count) {
    drop_monitors(w);
    w->monitors_arena = *arena;
    *arena = (Arena){0};
    w->found = found;
    w->monitor_count = count;
    w->monitors = NEW_ARRAY(&w->monitors_arena, WorkMonitor, count);
    for (size_t i = 0; i < count; i++)
        w->monitors[i] = (WorkMonitor){.m = &found[i], .note = note_for(w, found[i].id)};
    w->osd_open_on = -1;
    emit_monitors(w);
}

static Monitor *find_monitors(Worker *w, Arena *a, size_t *count) {
    DdcOptions options = DDC_DEFAULTS;
    options.sleep_multiplier = w->settings.sleep_multiplier;
    return monitors_find(a, &options, count);
}

void worker_discover(Worker *w, bool fresh) {
    if (fresh) caps_cache_clear();
    drop_monitors(w); // first, so that no monitor is open twice
    Arena arena = {0};
    size_t count = 0;
    Monitor *found = find_monitors(w, &arena, &count);
    use_monitors(w, &arena, found, count);
}

// A monitor stopped answering. A driver restart gives it a new handle, so look for monitors again,
// but only once.
void worker_recover(Worker *w, size_t index) {
    if (index >= w->monitor_count) return;
    MonitorNote *note = w->monitors[index].note;
    if (!note->retried) {
        note->retried = true;
        worker_discover(w, false);
        return;
    }
    WorkerEvent e = monitor_event(WE_FAILED, index);
    e.text = ddc_hint(&e.arena);
    worker_emit(w, e);
}

static bool any_retried(const Worker *w) {
    for (const MonitorNote *n = w->notes; n; n = n->next)
        if (n->retried) return true;
    return false;
}

static bool same_displays(const Worker *w, const OsDisplay *displays, size_t count) {
    if (count != w->display_count) return false;
    for (size_t i = 0; i < count; i++) {
        const OsDisplay *a = &w->displays[i], *b = &displays[i];
        if (!str_eq(a->id, b->id) || a->width != b->width || a->height != b->height) return false;
    }
    return true;
}

static bool same_monitors(const Worker *w, const Monitor *found, size_t count) {
    if (count != w->monitor_count) return false;
    for (size_t i = 0; i < count; i++) {
        const Monitor *m = w->monitors[i].m;
        if (!str_eq(m->id, found[i].id) || !str_eq(m->model, found[i].model)) return false;
    }
    return true;
}

// The same monitors under new handles: those that had stopped answering and do so again are read
// anew.
static void take_recovered(Worker *w, Arena *arena, Monitor *found, size_t count) {
    Vcp unused;
    bool any = false;
    for (size_t i = 0; i < count; i++) {
        WorkMonitor *mine = &w->monitors[i];
        if (!mine->note->retried || !monitor_get(&found[i], VCP_BRIGHTNESS, &unused, NULL))
            continue;
        mine->note->retried = false;
        mine->loaded = false;
        any = true;
    }
    if (!any) {
        monitors_close(found, count);
        arena_release(arena);
        return;
    }
    // Every handle is replaced, not just the recovered one: the old ones belong to one arena.
    WorkMonitor *list = NEW_ARRAY(arena, WorkMonitor, count);
    for (size_t i = 0; i < count; i++) {
        list[i] = w->monitors[i];
        list[i].m = &found[i];
    }
    drop_monitors(w);
    w->monitors_arena = *arena;
    w->found = found;
    w->monitors = list;
    w->monitor_count = count;
}

void worker_check_displays(Worker *w) {
    Arena arena = {0};
    size_t count = 0;
    const OsDisplay *displays = os_displays(&arena, &count);
    bool same = same_displays(w, displays, count);
    arena_release(&arena);
    if (same && !any_retried(w)) return;
    if (!same) worker_emit_os(w);

    Monitor *found = find_monitors(w, &arena, &count);
    if (same_monitors(w, found, count))
        take_recovered(w, &arena, found, count);
    else
        use_monitors(w, &arena, found, count);
}

// ---- reading settings

bool os_sends_hdr(const Worker *w, const Monitor *m) {
    for (size_t i = 0; i < w->display_count; i++) {
        if (w->displays[i].hdr_enabled && same_display_id(w->displays[i].id, m->id)) return true;
    }
    return false;
}

static LockKind lock_kind(const Feature *f, const char *text, bool os_hdr) {
    if (str_eq(f->key, "hdr")) return LOCK_NO_HDR_SIGNAL;
    if (is_any(f->key, "red", "green", "blue", NULL)
        && str_eqi(text, "set Color Temperature to User"))
        return LOCK_COLOR_TEMP;
    if (!is_any(text, "n/a", "n/a in current mode", NULL)) return LOCK_OTHER;
    if (!is_any(f->group, "Picture", "Color", "Gaming", "GamePlus", NULL)) return LOCK_UNAVAILABLE;
    bool hdr_locks_it = is_any(f->group, "Picture", "Color", NULL) && !str_eq(f->key, "brightness");
    return os_hdr && hdr_locks_it ? LOCK_OS_HDR : LOCK_PICTURE_MODE;
}

static void set_lock(FeatureState *s, LockKind kind, const char *text, const char *mode) {
    s->lock = kind;
    switch (kind) {
    case LOCK_NONE: s->lock_text[0] = 0; return;
    case LOCK_OS_HDR:
        copy_text(s->lock_text, sizeof s->lock_text, "Locked while OS HDR is active");
        return;
    case LOCK_NO_HDR_SIGNAL:
        copy_text(s->lock_text, sizeof s->lock_text,
                  "No HDR signal detected — enable OS HDR first");
        return;
    case LOCK_COLOR_TEMP:
        copy_text(s->lock_text, sizeof s->lock_text, "Set Color Temperature to User");
        return;
    case LOCK_UNAVAILABLE:
        copy_text(s->lock_text, sizeof s->lock_text, "Not currently available");
        return;
    case LOCK_PICTURE_MODE:
        if (str_empty(mode))
            copy_text(s->lock_text, sizeof s->lock_text, "Not available in this picture mode");
        else
            snprintf(s->lock_text, sizeof s->lock_text, "Not available in %s mode", mode);
        return;
    case LOCK_OTHER:
        copy_text(s->lock_text, sizeof s->lock_text, text);
        s->lock_text[0] = (char)to_upper((u8)s->lock_text[0]);
        return;
    }
}

// Offers the choices the monitor lists for this code, or all of them when it lists none.
static void find_offered(Monitor *m, const Feature *f, u64 offered[2]) {
    size_t declared_count = 0;
    const Caps *caps = f->choice_count ? monitor_caps(m, NULL) : NULL;
    const u16 *declared = caps ? caps_values(caps, f->code, &declared_count) : NULL;
    offered[0] = offered[1] = 0;
    for (size_t i = 0; i < f->choice_count && i < MAX_CHOICES; i++) {
        if (declared_count && choice_is_declared(f, f->choices[i].raw, declared, declared_count))
            offered[i / 64] |= 1ull << i % 64;
    }
    if (!offered[0] && !offered[1]) offered[0] = offered[1] = ~0ull;
}

void read_state(Monitor *m, const Feature *f, ReadCache *cache, bool os_hdr, const char *mode,
                FeatureState *out) {
    *out = (FeatureState){.def = *f, .supported = true};
    find_offered(m, f, out->offered);
    if (f->kind == KIND_ACTION) return;
    Reading r;
    Err err;
    if (!monitor_read(m, f, cache, &r, &err)) {
        out->supported = false;
        set_lock(out, LOCK_OTHER, err.msg, NULL);
        return;
    }
    out->current = r.current;
    out->max = r.max;
    out->on = r.is_toggle && r.on;
    out->selected = r.selected;
    copy_text(out->text, sizeof out->text, r.text);
    if (r.unavailable) set_lock(out, lock_kind(f, r.text, os_hdr), r.text, mode);
    out->undoable = !r.unavailable && monitor_is_undoable(m, f)
                    && (f->kind != KIND_ENUM || r.selected);
}

ModeName mode_name(Monitor *m, ReadCache *cache) {
    ModeName name = {{0}};
    Reading r;
    const Feature *f = monitor_feature(m, "mode");
    if (f && monitor_read(m, f, cache, &r, NULL) && !r.unavailable)
        copy_text(name.text, sizeof name.text, r.text);
    return name;
}

bool worker_read_state(Worker *w, size_t index, const char *key, FeatureState *out) {
    Monitor *m = worker_monitor(w, index);
    const Feature *f = m ? monitor_feature(m, key) : NULL;
    if (!f) return false;
    read_state(m, f, NULL, os_sends_hdr(w, m), NULL, out);
    return out->supported;
}

bool worker_reload_feature(Worker *w, size_t index, const char *key) {
    WorkerEvent e = monitor_event(WE_FEATURES, index);
    e.data = NEW(&e.arena, FeatureState);
    e.count = 1;
    if (!worker_read_state(w, index, key, e.data)) {
        arena_release(&e.arena);
        return false;
    }
    worker_emit(w, e);
    return true;
}

static size_t add_unsupported(Monitor *m, FeatureState *out, size_t count) {
    Arena t = {0};
    FeatureList all;
    size_t all_count = monitor_features(m, true, all);
    for (size_t i = 0; i < all_count; i++) {
        const char *reason = monitor_unsupported(m, all[i], &t);
        if (!reason) continue;
        FeatureState *s = &out[count++];
        *s = (FeatureState){.def = *all[i], .offered = {~0ull, ~0ull}};
        set_lock(s, LOCK_OTHER, reason, NULL);
    }
    arena_release(&t);
    return count;
}

void worker_load(Worker *w, size_t index) {
    Monitor *m = worker_monitor(w, index);
    if (!m) return;
    WorkMonitor *work = &w->monitors[index];
    WorkerEvent e = monitor_event(WE_LOADED, index);
    FeatureState *list = e.data = NEW_ARRAY(&e.arena, FeatureState, 2 * MAX_FEATURES);
    ReadCache cache = {.arena = &e.arena};
    FeatureList defs;
    size_t def_count = monitor_features(m, false, defs), readable = 0, answered = 0;
    bool os_hdr = os_sends_hdr(w, m);
    ModeName mode = mode_name(m, &cache);
    for (size_t i = 0; i < def_count; i++) {
        bool can_read = defs[i]->kind != KIND_ACTION;
        read_state(m, defs[i], &cache, os_hdr, mode.text, &list[e.count]);
        readable += can_read;
        if (!list[e.count].supported) continue;
        answered += can_read;
        e.count++;
    }
    work->loaded = true;
    if (readable && !answered) {
        arena_release(&e.arena);
        worker_recover(w, index);
        return;
    }
    if (w->all_vcp) e.count = add_unsupported(m, list, e.count);
    work->note->retried = false;
    for (size_t i = 0; i < e.count; i++) {
        if (str_eq(list[i].def.key, "pip-mode") && list[i].current)
            w->last_pip_mode = list[i].current;
    }
    if (!work->has_base) {
        monitor_undo_snapshot(m, &cache, &work->base);
        work->has_base = e.on = true;
    }
    worker_emit(w, e);
}

bool worker_load_next(Worker *w) {
    if (w->active < w->monitor_count && !w->monitors[w->active].loaded) {
        worker_load(w, w->active);
        return true;
    }
    for (size_t i = 0; i < w->monitor_count; i++) {
        if (w->monitors[i].loaded) continue;
        worker_load(w, i);
        return true;
    }
    return false;
}
