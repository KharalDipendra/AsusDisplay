#include "monitor_rows.h"
#include "base/clock.h"
#include "base/str_list.h"
#include "base/text.h"
#include <stdio.h>

const Row *monitor_row(const MonitorView *m, SettingId id) {
    if (!m) return NULL;
    const Row *r = &m->rows[id];
    return r->state.setting && !r->state.lack ? r : NULL;
}

const Row *monitors_row(const MonitorsView *v, SettingId id) {
    return monitor_row(monitors_active(v), id);
}

// ---- why one can't be changed

static const char *lack_sentence(const Row *r, char out[160]) {
    char text[LACK_TEXT];
    lack_text(r->state.lack, r->state.setting, text);
    copy_text(out, 160, text);
    out[0] = (char)to_upper((u8)out[0]);
    return out;
}

static const char *mode_sentence(const MonitorView *m, char out[160]) {
    const Row *mode = &m->rows[SETTING_MODE];
    char name[READING_TEXT];
    if (!mode->state.setting || mode->state.lack || mode->state.now.lock)
        return "Not available in this picture mode";
    reading_text(mode->state.setting, &mode->state.now, name);
    snprintf(out, 160, "Not available in %s mode", name);
    return out;
}

// The monitor only says that it can't be changed, and leaves the reason to us.
static const char *unavailable_sentence(const MonitorView *m, SettingId id, bool gets_hdr,
                                        char out[160]) {
    switch (setting_group(id)) {
    case GROUP_PICTURE:
    case GROUP_COLOR:
        if (id != SETTING_BRIGHTNESS && gets_hdr) return "Locked while OS HDR is active";
        return mode_sentence(m, out);
    case GROUP_GAMING:
    case GROUP_GAMEPLUS: return mode_sentence(m, out);
    default: return "Not currently available";
    }
}

const char *row_lock_text(const MonitorView *m, const Row *r, bool gets_hdr, char out[160]) {
    SettingId id = r->state.setting->id;
    if (r->state.lack) return lack_sentence(r, out);
    switch (r->state.now.lock) {
    case LOCK_NONE: return NULL;
    case LOCK_NEEDS_USER_TEMPERATURE: return "Set Color Temperature to User";
    case LOCK_NEEDS_DISTANCE: return "Turn on the detection distance first";
    case LOCK_BY_MODE:
    case LOCK_UNEXPLAINED: break;
    }
    if (id == SETTING_HDR) return "No HDR signal detected — enable OS HDR first";
    return unavailable_sentence(m, id, gets_hdr, out);
}

bool row_is_usable(const Row *r) {
    return r && r->state.setting && !r->state.lack && !r->state.now.lock;
}

// ---- choices

// `place` is that in the catalog.
static bool row_offers(const Row *r, size_t place) {
    return r->state.offered[place / 64] >> (place % 64) & 1;
}

static bool can_be_chosen(const Row *r, size_t place) {
    const Setting *s = r->state.setting;
    if (s->id == SETTING_HDR && s->choices[place].value == NO_HDR_SIGNAL) return false;
    return row_offers(r, place);
}

RowChoices row_choices(const Row *r) {
    RowChoices choices = {.count = 0};
    if (!r) return choices;
    const Setting *s = r->state.setting;
    size_t known = MIN(s->choice_count, CHOICES_MAX);
    for (size_t i = 0; i < known; i++)
        if (can_be_chosen(r, i)) choices.at[choices.count++] = &s->choices[i];
    return choices;
}

const Choice *row_chosen(const Row *r) {
    if (r->state.lack || reading_is_held_back(&r->state.now)) return NULL;
    const Setting *s = r->state.setting;
    const Choice *choice = choice_with_value(s, r->state.now.value);
    return choice && row_offers(r, (size_t)(choice - s->choices)) ? choice : NULL;
}

bool row_has_choice(const Row *r, u16 value) {
    RowChoices choices = row_choices(r);
    for (size_t i = 0; i < choices.count; i++)
        if (choices.at[i]->value == value) return true;
    return false;
}

// ---- what was changed

bool row_is_syncing(const Row *r) {
    return r->request && now_ms() >= r->sent_at + SYNCING_AFTER_MS;
}

bool row_is_changed(const MonitorsView *v, const MonitorView *m, const Row *r) {
    const SettingState *s = &r->state;
    if (!row_is_usable(r) || !s->has_base || m->is_comparing) return false;
    // Not the person's doing.
    if (v->is_idle_dimmed && s->setting->id == SETTING_BRIGHTNESS) return false;
    return s->now.value != s->base;
}

size_t monitor_changes(const MonitorsView *v, const MonitorView *m) {
    size_t count = 0;
    for (size_t id = 0; id < SETTING_COUNT; id++)
        count += row_is_changed(v, m, &m->rows[id]);
    return count;
}

bool monitor_has_footer(const MonitorsView *v, const MonitorView *m) {
    return m->is_read && (m->is_comparing || m->footer_until || monitor_changes(v, m));
}

char *monitors_changes_text(Arena *a, const MonitorsView *v) {
    StrList parts = {.arena = a};
    for (size_t i = 0; i < v->count; i++) {
        const MonitorView *m = v->at[v->present[i]];
        size_t count = monitor_changes(v, m);
        if (!count) continue;
        list_push(&parts, str_fmt(a, "%s (%zu %s)", m->info.model.name, count,
                                  count == 1 ? "change" : "changes"));
    }
    return list_join(a, &parts, ", ");
}

// ---- names

char *monitor_label(Arena *a, const MonitorsView *v, const MonitorView *m) {
    const char *model = m->info.model.name;
    size_t alike = 0, place = 0;
    for (size_t i = 0; i < v->count; i++) {
        const MonitorView *other = v->at[v->present[i]];
        alike += str_eq(other->info.model.name, model);
        if (other == m) place = i + 1;
    }
    return alike > 1 ? str_fmt(a, "%s (%zu)", model, place) : str_dup(a, model);
}

char *monitor_details(Arena *a, const MonitorView *m) {
    const MonitorInfo *info = &m->info;
    StrList parts = {.arena = a};
    if (info->model.is_oled)
        list_push(&parts, "OLED");
    else if (info->model.line == LINE_PROART)
        list_push(&parts, "ProArt");
    if (!str_empty(info->connector)) list_push(&parts, info->connector);
    return list_join(a, &parts, " · ");
}
