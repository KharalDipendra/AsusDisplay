#include "monitors_view.h"
#include "monitor_rows.h"
#include "base/text.h"
#include "desktop/clipboard.h"

const MonitorView *monitors_get(const MonitorsView *v, MonitorHandle monitor) {
    for (size_t i = 0; i < v->count; i++)
        if (v->present[i] == monitor) return v->at[monitor];
    return NULL;
}

const MonitorView *monitors_active(const MonitorsView *v) {
    return monitors_get(v, v->active);
}

void monitors_ask(const MonitorsView *v, RequestKind kind) {
    request_send((Request){.kind = kind, .monitor = v->active});
}

// ---- monitors come and go

void monitors_find_again(MonitorsView *v) {
    v->is_searching = true;
    request_send((Request){.kind = REQUEST_FIND_MONITORS});
    request_send((Request){.kind = REQUEST_FIND_LIGHTBAR});
}

void monitors_show(MonitorsView *v, MonitorHandle monitor) {
    if (!monitors_get(v, monitor)) return;
    v->active = monitor;
    v->at[monitor]->footer_until = 0;
    monitors_ask(v, REQUEST_SHOWN);
    monitors_ask(v, REQUEST_READ);
}

// Room for this handle and all below it. Those that are there already keep their place in memory.
static void make_room(MonitorsView *v, MonitorHandle handle) {
    size_t count = (size_t)handle + 1;
    if (count <= v->handle_count) return;
    MonitorView **at = NEW_ARRAY(&v->arena, MonitorView *, count);
    MonitorHandle *present = NEW_ARRAY(&v->arena, MonitorHandle, count);
    for (size_t i = 0; i < count; i++)
        at[i] = i < v->handle_count ? v->at[i] : NEW(&v->arena, MonitorView);
    for (size_t i = 0; i < v->count; i++)
        present[i] = v->present[i];
    v->at = at;
    v->present = present;
    v->handle_count = count;
}

// Everything is read again, except the factory's report: that never changes.
static void begin_again(MonitorView *m, const MonitorInfo *info) {
    MonitorView fresh = {.report = m->report, .report_arena = m->report_arena};
    Arena *a = &fresh.info_arena;
    fresh.info = *info;
    fresh.info.id = str_dup(a, info->id);
    fresh.info.connector = str_dup(a, info->connector);
    fresh.info.serial = str_dup(a, info->serial);
    fresh.info.model.name = str_dup(a, info->model.name);
    arena_release(&m->info_arena);
    arena_release(&m->firmware_arena);
    *m = fresh;
}

static void take_monitors(MonitorsView *v, const Event *e) {
    v->count = 0;
    for (size_t i = 0; i < e->monitors.count; i++) {
        const MonitorInfo *info = &e->monitors.at[i];
        make_room(v, info->handle);
        begin_again(v->at[info->handle], info);
        v->present[v->count++] = info->handle;
    }
    v->is_searching = false;
    copy_text(v->hint, sizeof v->hint, e->monitors.hint ? e->monitors.hint : "");
    if (v->count) monitors_show(v, monitors_active(v) ? v->active : v->present[0]);
}

// ---- the settings of a monitor

static bool is_newer(const Row *r, u32 answers) {
    return r->request > answers;
}

// What was sent after the service looked stays on screen: this answer cannot know about it yet.
static void take_state(MonitorView *m, const SettingState *state, u32 answers) {
    Row *r = &m->rows[state->setting->id];
    u16 sent = r->state.now.value;
    r->state = *state;
    if (is_newer(r, answers))
        r->state.now.value = sent;
    else
        r->request = 0;
}

static bool is_listed(const Event *e, size_t id) {
    for (size_t i = 0; i < e->settings.count; i++)
        if (e->settings.at[i].setting->id == id) return true;
    return false;
}

static void take_all_settings(MonitorView *m, const Event *e) {
    for (size_t id = 0; id < SETTING_COUNT; id++)
        if (!is_listed(e, id)) m->rows[id] = (Row){0};
    for (size_t i = 0; i < e->settings.count; i++)
        take_state(m, &e->settings.at[i], e->answers);
    m->is_read = true;
    m->is_lost = false;
    m->is_changing_mode = m->rows[SETTING_MODE].request != 0;
}

static void take_some_settings(MonitorView *m, const Event *e) {
    // Without the rest there is nothing to show yet, and the rest is on its way.
    if (!m->is_read) return;
    for (size_t i = 0; i < e->settings.count; i++)
        take_state(m, &e->settings.at[i], e->answers);
    if (e->settings.is_new_mode && !is_newer(&m->rows[SETTING_MODE], e->answers))
        m->is_changing_mode = false;
}

static void take_edit_done(MonitorView *m, const Event *e) {
    Row *r = &m->rows[e->edit_done.id];
    if (is_newer(r, e->answers)) return;
    r->request = 0;
    if (e->edit_done.id == SETTING_MODE) m->is_changing_mode = false;
}

static void take_lost(MonitorsView *v, MonitorView *m, const Event *e) {
    m->is_lost = true;
    m->is_changing_mode = false;
    for (size_t id = 0; id < SETTING_COUNT; id++)
        m->rows[id].request = 0;
    if (e->lost.hint) copy_text(v->hint, sizeof v->hint, e->lost.hint);
}

static void take_firmware(MonitorView *m, Event *e) {
    FirmwareCheck *check = NEW(&e->arena, FirmwareCheck);
    *check = e->firmware;
    m->firmware = check;
    arena_move(&m->firmware_arena, &e->arena);
}

static void take_about_one(MonitorsView *v, MonitorView *m, Event *e) {
    switch (e->kind) {
    case EVENT_SETTINGS:
        if (!e->settings.is_all) {
            take_some_settings(m, e);
            break;
        }
        take_all_settings(m, e);
        v->hint[0] = 0;
        break;
    case EVENT_LOST: take_lost(v, m, e); break;
    case EVENT_EDIT_DONE: take_edit_done(m, e); break;
    case EVENT_COMPARING: m->is_comparing = e->comparing.on; break;
    case EVENT_FIRMWARE: take_firmware(m, e); break;
    case EVENT_COLOR_REPORT:
        m->report = e->color_report;
        arena_move(&m->report_arena, &e->arena);
        break;
    default: break;
    }
}

void monitors_take(MonitorsView *v, Event *e) {
    if (e->kind == EVENT_MONITORS)
        take_monitors(v, e);
    else if (e->kind == EVENT_IDLE_DIMMED)
        v->is_idle_dimmed = e->idle_dimmed.on;
    else if (monitors_get(v, e->monitor))
        take_about_one(v, v->at[e->monitor], e);
}

// ---- what is only shown for a moment

// The footer stays for a moment after the last change is gone. Dragging a slider past its old value
// would make it flicker.
static bool follow_changes(const MonitorsView *v, MonitorView *m, u64 now) {
    enum { FOOTER_STAYS_MS = 2500 };
    bool had_changes = m->had_changes;
    m->had_changes = m->is_comparing || monitor_changes(v, m);
    if (m->had_changes)
        m->footer_until = 0;
    else if (had_changes && !m->is_done_with_changes)
        m->footer_until = now + FOOTER_STAYS_MS;
    if (!m->had_changes) m->is_done_with_changes = false;
    bool is_over = m->footer_until && now >= m->footer_until;
    if (is_over) m->footer_until = 0;
    return is_over || m->had_changes != had_changes;
}

// When the next answer has taken long enough to say so. 0 when all are shown or answered.
static u64 next_badge(const MonitorsView *v, u64 now) {
    u64 next = 0;
    for (size_t i = 0; i < v->count; i++) {
        const MonitorView *m = v->at[v->present[i]];
        for (size_t id = 0; id < SETTING_COUNT; id++) {
            u64 at = m->rows[id].sent_at + SYNCING_AFTER_MS;
            if (m->rows[id].request && at > now && (!next || at < next)) next = at;
        }
    }
    return next;
}

bool monitors_tick(MonitorsView *v, u64 now) {
    bool changed = v->badge_at && now >= v->badge_at;
    v->badge_at = next_badge(v, now);
    for (size_t i = 0; i < v->count; i++)
        changed |= follow_changes(v, v->at[v->present[i]], now);
    return changed;
}

u64 monitors_next_tick(const MonitorsView *v) {
    u64 next = v->badge_at ? v->badge_at : UINT64_MAX;
    for (size_t i = 0; i < v->count; i++) {
        u64 footer_until = v->at[v->present[i]]->footer_until;
        if (footer_until) next = MIN(next, footer_until);
    }
    return next;
}

void monitors_release(MonitorsView *v) {
    for (size_t i = 0; i < v->handle_count; i++) {
        arena_release(&v->at[i]->info_arena);
        arena_release(&v->at[i]->firmware_arena);
        arena_release(&v->at[i]->report_arena);
    }
    arena_release(&v->arena);
}
