#include "monitors_edit.h"
#include "monitor_rows.h"
#include "base/clock.h"
#include "base/text.h"

// Red, green and blue belong to the temperature "User". Shown right away, because the monitor takes
// a while to say so. ProArt monitors have no such rule.
static void show_expected_gains(MonitorView *m, u16 temperature) {
    static const SettingId GAINS[] = {SETTING_RED, SETTING_GREEN, SETTING_BLUE};
    const Choice *user = choice_named(m->rows[SETTING_COLOR_TEMP].state.setting, "user");
    bool are_free = user && user->value == temperature;
    if (m->info.model.line == LINE_PROART) return;
    for (size_t i = 0; i < COUNT(GAINS); i++) {
        if (!monitor_row(m, GAINS[i])) continue;
        Lock *lock = &m->rows[GAINS[i]].state.now.lock;
        if (!are_free)
            *lock = LOCK_NEEDS_USER_TEMPERATURE;
        else if (*lock == LOCK_NEEDS_USER_TEMPERATURE)
            *lock = LOCK_NONE;
    }
}

static void show_expected(MonitorView *m, SettingId id, u16 value, u32 request) {
    if (!monitor_row(m, id)) return;
    Row *r = &m->rows[id];
    r->state.now.value = value;
    if (id == SETTING_COLOR_TEMP) show_expected_gains(m, value);
    // The service does not run, so no answer will come.
    if (!request) return;
    r->request = request;
    r->sent_at = now_ms();
    if (id == SETTING_MODE) m->is_changing_mode = true;
}

void monitors_edit(MonitorsView *v, MonitorHandle monitor, Edit edit, bool keep) {
    if (!monitors_get(v, monitor)) return;
    MonitorView *m = v->at[monitor];
    m->is_done_with_changes = false;
    u32 request = request_send(
        (Request){.kind = REQUEST_EDIT, .monitor = monitor, .edit = {.edit = edit, .keep = keep}});
    show_expected(m, edit.id, (u16)edit.amount, request);
}

void monitors_edit_all_brightness(MonitorsView *v, i32 value, bool keep) {
    enum { PERCENT = 100 };
    const Row *shown = monitors_row(v, SETTING_BRIGHTNESS);
    i32 moved = shown ? value - shown->state.now.value : 0;
    for (size_t i = 0; i < v->count; i++) {
        const Row *r = monitor_row(v->at[v->present[i]], SETTING_BRIGHTNESS);
        bool is_known = shown && r;
        i32 wanted = is_known ? r->state.now.value + moved : value;
        i32 most = is_known ? MAX(r->state.now.max, 1) : PERCENT;
        Edit edit = {.id = SETTING_BRIGHTNESS, .amount = CLAMP(wanted, 0, most)};
        monitors_edit(v, v->present[i], edit, keep);
    }
}

// The service adds, because it knows the value when a wheel turns faster than answers come back.
void monitors_step_brightness(const MonitorsView *v, int steps, bool all) {
    const Edit step = {.id = SETTING_BRIGHTNESS, .kind = EDIT_STEP, .amount = steps};
    for (size_t i = 0; i < v->count; i++) {
        if (v->present[i] != v->active && !all) continue;
        request_send((Request){
            .kind = REQUEST_EDIT, .monitor = v->present[i], .edit = {.edit = step, .keep = true}});
    }
}

static const Choice *active_choice(const MonitorsView *v, SettingId id, const char *name) {
    const Row *r = monitors_row(v, id);
    return r ? choice_named(r->state.setting, name) : NULL;
}

void monitors_standby(MonitorsView *v) {
    const Choice *standby = active_choice(v, SETTING_POWER, "standby");
    if (!standby) return;
    monitors_edit(v, v->active,
                  (Edit){.id = SETTING_POWER, .amount = standby->value, .force = true}, false);
}

void monitors_choose_user_temperature(MonitorsView *v) {
    const Choice *user = active_choice(v, SETTING_COLOR_TEMP, "user");
    if (user)
        monitors_edit(v, v->active, (Edit){.id = SETTING_COLOR_TEMP, .amount = user->value}, false);
}

// ---- keeping and going back

static void end_changes(MonitorsView *v, RequestKind kind) {
    if (!monitors_active(v)) return;
    v->at[v->active]->is_done_with_changes = true;
    v->at[v->active]->footer_until = 0;
    monitors_ask(v, kind);
}

void monitors_revert_all(MonitorsView *v) {
    end_changes(v, REQUEST_REVERT);
}

void monitors_keep(MonitorsView *v) {
    end_changes(v, REQUEST_KEEP);
}

void monitors_compare(const MonitorsView *v, bool show_saved) {
    request_send(
        (Request){.kind = REQUEST_COMPARE, .monitor = v->active, .compare = {.on = show_saved}});
}

// Otherwise the edited values would be lost: only the service has them.
void monitors_end_comparing(const MonitorsView *v) {
    for (size_t i = 0; i < v->count; i++)
        if (v->at[v->present[i]]->is_comparing)
            request_send((Request){.kind = REQUEST_COMPARE, .monitor = v->present[i]});
}

// ---- files

void monitors_download_firmware(const MonitorsView *v, const char *url, const char *folder) {
    Request r = {.kind = REQUEST_DOWNLOAD_FIRMWARE, .monitor = v->active};
    r.download_firmware.url = str_dup(&r.arena, url);
    r.download_firmware.folder = str_dup(&r.arena, folder);
    request_send(r);
}

static const ColorReport *report_of(const MonitorsView *v, const char *serial) {
    for (size_t i = 0; i < v->count; i++) {
        const ColorReport *report = v->at[v->present[i]]->report;
        if (report && str_eq(report->serial, serial)) return report;
    }
    return NULL;
}

// The person took a while to choose a file, so another monitor may be active or this one gone.
Notice monitors_save_color_report(const MonitorsView *v, const char *serial, const char *path) {
    const ColorReport *report = report_of(v, serial);
    Err err;
    if (!report)
        return notice_error("Failed to save report: the monitor is not connected any more");
    if (!color_report_save(report, path, &err))
        return notice_error("Failed to save report: %s", err.msg);
    return notice_done("Saved color report to %s", path);
}
