// Carrying out what the command-line tool asks for, in the tool itself or in the app.
#include "query.h"
#include "base/text.h"
#include "monitor/finder.h"
#include "saved/profiles.h"

u32 query_time_limit_ms(QueryKind kind) {
    enum { QUICK = 8000, SLOW = 20000 };
    // Every setting is read, or many are written.
    bool is_slow = kind == QUERY_STATUS || kind == QUERY_APPLY_PROFILE;
    return is_slow ? SLOW : QUICK;
}

// ---- rows

static MonitorRow monitor_row(size_t index, const Monitor *m) {
    MonitorRow row = {
        .index = index,
        .id = m->id,
        .model = m->model.name,
        .connector = m->connector,
        .line = product_line_name(m->model.line),
        .is_asus = m->is_asus,
        .is_oled = m->model.is_oled,
    };
    if (m->has_edid) row.manufacturer = m->edid.manufacturer;
    if (m->has_edid && m->edid.has_serial) row.serial = m->edid.serial;
    return row;
}

static SettingRow setting_row(Arena *a, const Monitor *m, const Setting *s) {
    return (SettingRow){
        .id = m->id,
        .model = m->model.name,
        .key = setting_key(s->id),
        .label = s->label,
        .group = group_name(setting_group(s->id)),
        .code = str_fmt(a, "0x%02X", s->code),
    };
}

static void put_reading(Arena *a, const Setting *s, const Reading *r, SettingRow *row) {
    const Choice *choice = NULL;
    if (s->kind == CHOICE && !reading_is_held_back(r)) choice = choice_with_value(s, r->value);
    Vcp numbers = reading_numbers(s, r);
    char text[READING_TEXT];
    reading_text(s, r, text);
    row->was_read = true;
    row->text = str_dup(a, text);
    row->current = numbers.current;
    row->max = numbers.max;
    row->is_locked = r->lock != LOCK_NONE;
    row->is_switch = s->kind == SWITCH;
    row->is_on = row->is_switch && r->value;
    row->selected = choice ? choice->name : NULL;
}

// ---- one monitor

// A query on its way through the monitors.
typedef struct {
    Arena *arena;
    const Query *query;
    // Of QUERY_APPLY_PROFILE.
    Profile profile;
    // The monitor whose turn it is, and its place among all.
    Monitor *monitor;
    size_t index;
    Answer *out;
    Err *err;
} Run;

static void note_change(Run *run, SettingId id, const Effect *effect) {
    Answer *out = run->out;
    out->changes[out->change_count++] = (Change){run->index, id, *effect};
}

static StatusRow read_status(Arena *a, Monitor *m, bool all) {
    StatusRow status = {
        .id = m->id,
        .model = m->model.name,
        .connector = m->connector,
        .line = product_line_name(m->model.line),
        .is_oled = m->model.is_oled,
        .settings = NEW_ARRAY(a, SettingRow, SETTING_COUNT),
    };
    monitor_new_round(m);
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = all ? monitor_setting(m, id) : monitor_supported(m, id);
        if (!s || s->kind == ACTION) continue;
        SettingRow *row = &status.settings[status.count++];
        Reading reading;
        Err err;
        *row = setting_row(a, m, s);
        if (monitor_read(m, s, &reading, &err))
            put_reading(a, s, &reading, row);
        else
            row->error = str_dup(a, err.msg);
    }
    return status;
}

static const Setting *setting_called(Monitor *m, const char *key, Err *err) {
    const Setting *s = monitor_setting(m, setting_by_key(key));
    if (!s) fail(err, "unknown feature '%s', see 'features --all'", key);
    return s;
}

static bool get_setting(Run *run, SettingRow *row) {
    Monitor *m = run->monitor;
    const Setting *s = setting_called(m, run->query->get.key, run->err);
    Reading reading;
    monitor_new_round(m);
    if (!s || !monitor_read(m, s, &reading, run->err)) return false;
    *row = setting_row(run->arena, m, s);
    put_reading(run->arena, s, &reading, row);
    return true;
}

static bool change_setting(Run *run, SettingRow *row) {
    Monitor *m = run->monitor;
    const char *value = run->query->set.value;
    bool force = run->query->set.force;
    const Setting *s = setting_called(m, run->query->set.key, run->err);
    Edit edit;
    Effect effect;
    if (!s || !edit_is_allowed(s, force, run->err)) return false;
    // That the monitor has no such switch matters more than a word that is wrong for one.
    if (s->kind == SWITCH && !force && !monitor_supported(m, s->id))
        return fail(run->err, "%s does not support %s", m->model.name, setting_key(s->id));
    if (!edit_parse(s, value, force, &edit, run->err)) return false;
    if (!monitor_edit(m, edit, &effect, run->err)) return false;
    note_change(run, s->id, &effect);
    *row = setting_row(run->arena, m, s);
    row->group = NULL;
    row->text = value;
    return true;
}

static bool apply_profile(Run *run, AppliedRow *row) {
    const Monitor *m = run->monitor;
    const char *name = run->profile.name;
    monitor_new_round(run->monitor);
    int written = snapshot_write(run->monitor, &run->profile.values, true, run->err);
    if (written < 0) return false;
    note_change(run, SETTING_NONE, &(Effect){.reach = REACH_EVERYTHING});
    *row = (AppliedRow){
        .id = m->id,
        .model = m->model.name,
        .text = str_fmt(run->arena, "applied profile '%s' (%d settings)", name, written),
        .profile = name,
        .written = written,
    };
    return true;
}

static bool ask_monitor(Run *run) {
    Answer *out = run->out;
    size_t row = out->count;
    switch (out->kind) {
    case QUERY_MONITORS: break;
    case QUERY_STATUS:
        out->statuses[row] = read_status(run->arena, run->monitor, run->query->status.all);
        return true;
    case QUERY_GET: return get_setting(run, &out->settings[row]);
    case QUERY_SET: return change_setting(run, &out->settings[row]);
    case QUERY_APPLY_PROFILE: return apply_profile(run, &out->applied[row]);
    }
    return false;
}

// ---- all of them

static void list_monitors(Arena *a, const Monitor *monitors, size_t count, Answer *out) {
    out->monitors = NEW_ARRAY(a, MonitorRow, count);
    out->count = count;
    for (size_t i = 0; i < count; i++)
        out->monitors[i] = monitor_row(i, &monitors[i]);
}

static void make_room(Arena *a, size_t count, Answer *out) {
    switch (out->kind) {
    case QUERY_MONITORS: break;
    case QUERY_STATUS: out->statuses = NEW_ARRAY(a, StatusRow, count); break;
    case QUERY_GET:
    case QUERY_SET: out->settings = NEW_ARRAY(a, SettingRow, count); break;
    case QUERY_APPLY_PROFILE: out->applied = NEW_ARRAY(a, AppliedRow, count); break;
    }
    out->changes = NEW_ARRAY(a, Change, count);
}

bool query_run(Arena *a, Monitor *monitors, size_t count, const Query *query, Answer *out,
               Err *err) {
    *out = (Answer){.kind = query->kind};
    if (query->kind == QUERY_MONITORS) {
        list_monitors(a, monitors, count, out);
        return true;
    }
    Run run = {.arena = a, .query = query, .out = out, .err = err};
    if (query->kind == QUERY_APPLY_PROFILE
        && !profile_load(a, query->apply_profile.name, &run.profile, err))
        return false;
    size_t *picked, picked_count;
    if (!monitors_select(a, monitors, count, query->display, &picked, &picked_count, err))
        return false;
    make_room(a, picked_count, out);
    for (size_t i = 0; i < picked_count; i++) {
        run.index = picked[i];
        run.monitor = &monitors[picked[i]];
        if (!ask_monitor(&run)) return false;
        out->count++;
    }
    return true;
}
