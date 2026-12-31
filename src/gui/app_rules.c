// Profiles, the schedule, the automatic picture mode, the light bar's own rules, and taking back what was removed.
//
// Each configuration is edited here and sent to the worker as a whole; it saves the file and answers with what is in effect.
#include "app_parts.h"

// ---------------------------------------------------------------- lists

// A copy with room for one more element at the end.
static void *list_with_room(Arena *a, const void *from, size_t count, size_t size) {
    u8 *list = arena_alloc(a, (count + 1) * size);
    if (count) memcpy(list, from, count * size);
    return list;
}
static void list_remove(void *list, size_t *count, size_t i, size_t size) {
    u8 *at = (u8 *)list + i * size;
    --*count;
    memmove(at, at + size, (*count - i) * size);
}

// ---------------------------------------------------------------- ids of rules and entries: "rule-3", "sched-2200-4"

static void note_id(App *a, const char *id) {
    const char *dash = id ? strrchr(id, '-') : NULL;
    i64 number;
    const char *digits = dash ? dash + 1 : id;
    if (digits && is_digit((u8)*digits) && parse_number(digits, &number) && (u64)number >= a->next_id) a->next_id = (u64)number + 1;
}

void app_note_ids(App *a) {
    for (size_t i = 0; i < a->appsync.rule_count; i++) note_id(a, a->appsync.rules[i].id);
    for (size_t i = 0; i < a->schedule.count; i++) note_id(a, a->schedule.entries[i].id);
}

static u64 take_id(App *a) { return a->next_id++; }

// ---------------------------------------------------------------- sending a configuration

static void send_schedule(App *a) {
    Command c = {.kind = CMD_SCHEDULE};
    Schedule *copy = c.data = NEW(&c.arena, Schedule);
    *copy = schedule_copy(&c.arena, &a->schedule);
    a->seq_schedule = commands_push(c);
    a->dirty = true;
}
static void send_appsync(App *a) {
    Command c = {.kind = CMD_APPSYNC};
    AppSync *copy = c.data = NEW(&c.arena, AppSync);
    *copy = appsync_copy(&c.arena, &a->appsync);
    a->seq_appsync = commands_push(c);
    a->dirty = true;
}
static void send_bar_automation(App *a) {
    Command c = {.kind = CMD_BAR_AUTOMATION};
    LightbarConfig *copy = c.data = NEW(&c.arena, LightbarConfig);
    *copy = lightbar_config_copy(&c.arena, &a->lightbar.automation);
    a->seq_lightbar_auto = commands_push(c);
    a->dirty = true;
}

// ---------------------------------------------------------------- profiles

bool app_save_profile(App *a, const char *name) {
    Command c = {.kind = CMD_PROFILE_SAVE, .monitor = a->active};
    c.text = str_trim(&c.arena, name);
    if (*c.text) return commands_push(c) != 0;
    arena_release(&c.arena);
    app_message(a, true, "Type a name for the profile first");
    return false;
}

void app_apply_profile(App *a, const char *name, bool keep) {
    Command c = {.kind = CMD_PROFILE_APPLY, .monitor = a->active, .keep = keep};
    c.text = str_dup(&c.arena, name);
    commands_push(c);
}

static const Profile *find_profile(const App *a, const char *name) {
    for (size_t i = 0; i < a->profiles.count; i++) if (str_eqi(a->profiles.at[i].name, name)) return &a->profiles.at[i];
    return NULL;
}

void app_delete_profile(App *a, const char *name) {
    const Profile *p = find_profile(a, name);
    if (p) {
        arena_reset(&a->undo_arena);
        a->undo_profile = profile_copy(&a->undo_arena, p);
    }
    app_send_text(a, CMD_PROFILE_DELETE, name);
    app_toast(a, false, p ? UNDO_PROFILE : UNDO_NONE, "Deleted profile \"%s\"", name);
}

void app_export_profile(App *a, const char *name, const char *path, bool displaywidget_format) {
    Command c = {.kind = CMD_PROFILE_EXPORT, .monitor = a->active, .on = displaywidget_format};
    c.text = str_dup(&c.arena, name);
    c.path = str_dup(&c.arena, path);
    commands_push(c);
}

void app_import_profile(App *a, const char *path) {
    Command c = {.kind = CMD_PROFILE_IMPORT, .monitor = a->active};
    c.path = str_dup(&c.arena, path);
    commands_push(c);
}

// ---------------------------------------------------------------- schedule

void app_schedule_enable(App *a, bool on) {
    a->schedule.enabled = on;
    send_schedule(a);
}
void app_schedule_monitor(App *a, const char *model) {
    a->schedule.monitor = str_eqi(model, "all") ? NULL : str_dup(&a->schedule_arena, model);
    send_schedule(a);
}

static bool entry_target(Arena *arena, const char *target, ScheduleEntry *out) {
    i64 percent;
    out->brightness = -1;
    out->profile = NULL;
    if (!target) return false;
    if (str_starts(target, "profile:")) {
        out->profile = str_dup(arena, target + strlen("profile:"));
        out->name = str_fmt(arena, "Profile %s", out->profile);
        return true;
    }
    if (!str_starts(target, "bright:") || !parse_number(target + strlen("bright:"), &percent)) return false;
    if (percent < 0 || percent > UINT16_MAX) return false;
    out->brightness = (i32)percent;
    out->name = str_fmt(arena, "Brightness %d%%", out->brightness);
    return true;
}

static size_t entry_at(const Schedule *s, u8 hour, u8 minute) {
    size_t i = 0;
    while (i < s->count && (s->entries[i].hour != hour || s->entries[i].minute != minute)) i++;
    return i;
}

static int minute_of_day(const ScheduleEntry *e) { return e->hour * 60 + e->minute; }

// The list is kept in order of time; an entry with the same time as others goes after them.
static void insert_entry(App *a, ScheduleEntry entry) {
    Schedule *s = &a->schedule;
    size_t at = s->count;
    s->entries = list_with_room(&a->schedule_arena, s->entries, s->count, sizeof entry);
    for (; at && minute_of_day(&s->entries[at - 1]) > minute_of_day(&entry); at--) s->entries[at] = s->entries[at - 1];
    s->entries[at] = entry;
    s->count++;
}

bool app_schedule_add(App *a, u8 hour, u8 minute, const char *target) {
    Schedule *s = &a->schedule;
    ScheduleEntry entry = {.hour = MIN(hour, 23), .minute = MIN(minute, 59), .enabled = true};
    if (!entry_target(&a->schedule_arena, target, &entry)) {
        app_message(a, true, "Pick a brightness level or saved profile");
        return false;
    }
    size_t same = entry_at(s, entry.hour, entry.minute);
    if (same < s->count) {
        entry.id = s->entries[same].id;
        s->entries[same] = entry;
        app_message(a, false, "Updated %02u:%02u schedule", entry.hour, entry.minute);
    } else {
        entry.id = str_fmt(&a->schedule_arena, "sched-%02u%02u-%llu", entry.hour, entry.minute, (unsigned long long)take_id(a));
        insert_entry(a, entry);
    }
    send_schedule(a);
    return true;
}

void app_schedule_entry_enable(App *a, size_t entry, bool on) {
    if (entry >= a->schedule.count) return;
    a->schedule.entries[entry].enabled = on;
    send_schedule(a);
}

void app_schedule_remove(App *a, size_t entry) {
    Schedule *s = &a->schedule;
    if (entry >= s->count) return;
    arena_reset(&a->undo_arena);
    a->undo_schedule = schedule_copy(&a->undo_arena, s);
    ScheduleEntry removed = s->entries[entry];
    list_remove(s->entries, &s->count, entry, sizeof removed);
    send_schedule(a);
    app_toast(a, false, UNDO_SCHEDULE, "Removed schedule entry %02u:%02u", removed.hour, removed.minute);
}

// ---------------------------------------------------------------- automatic picture mode

void app_appsync_enable(App *a, bool on) {
    a->appsync.enabled = on;
    send_appsync(a);
}
void app_appsync_monitor(App *a, const char *model) {
    a->appsync.monitor = str_eqi(model, "active") ? NULL : str_dup(&a->appsync_arena, model);
    send_appsync(a);
}
void app_appsync_default_mode(App *a, i32 mode) {
    a->appsync.default_mode = mode;
    send_appsync(a);
}
void app_appsync_only_on_monitor(App *a, bool on) {
    a->appsync.only_when_on_monitor = on;
    send_appsync(a);
}

static bool rule_target(Arena *arena, const char *target, AppRule *out) {
    i64 mode;
    out->mode = -1;
    if (!target) return false;
    if (str_starts(target, "profile:")) {
        out->profile = str_dup(arena, target + strlen("profile:"));
        return true;
    }
    if (str_starts(target, "mode:")) target += strlen("mode:");
    if (!parse_number(target, &mode) || mode < 0 || mode > UINT16_MAX) return false;
    out->mode = (i32)mode;
    return true;
}

static char *without_exe(Arena *arena, const char *process) {
    size_t length = strlen(process), suffix = strlen(".exe");
    while (length >= suffix && !memcmp(process + length - suffix, ".exe", suffix)) length -= suffix;
    return str_dupn(arena, process, length);
}

bool app_appsync_add(App *a, const char *process, const char *target) {
    Arena *arena = &a->appsync_arena;
    AppSync *s = &a->appsync;
    AppRule rule = {.process = str_trim(arena, process), .enabled = true};
    if (!*rule.process || !rule_target(arena, target, &rule)) {
        app_message(a, true, "Type an app name and pick a picture mode or profile");
        return false;
    }
    rule.id = str_fmt(arena, "rule-%llu", (unsigned long long)take_id(a));
    rule.name = without_exe(arena, rule.process);
    s->rules = list_with_room(arena, s->rules, s->rule_count, sizeof rule);
    s->rules[s->rule_count++] = rule;
    send_appsync(a);
    return true;
}

void app_appsync_rule_enable(App *a, size_t rule, bool on) {
    if (rule >= a->appsync.rule_count) return;
    a->appsync.rules[rule].enabled = on;
    send_appsync(a);
}

void app_appsync_remove(App *a, size_t rule) {
    AppSync *s = &a->appsync;
    if (rule >= s->rule_count) return;
    arena_reset(&a->undo_arena);
    a->undo_appsync = appsync_copy(&a->undo_arena, s);
    const char *name = s->rules[rule].name;
    list_remove(s->rules, &s->rule_count, rule, sizeof *s->rules);
    send_appsync(a);
    app_toast(a, false, UNDO_APPSYNC, "Removed rule \"%s\"", name);
}

// ---------------------------------------------------------------- light bar

void app_lightbar_auto_mode(App *a, LightbarAuto mode) {
    if (!a->has_lightbar) return;
    a->lightbar.automation.mode = mode;
    send_bar_automation(a);
}
void app_lightbar_auto_off(App *a, LightbarAutoOff off) {
    if (!a->has_lightbar) return;
    a->lightbar.automation.auto_off = off;
    send_bar_automation(a);
}

bool app_lightbar_rule_add(App *a, const char *process, const char *preset) {
    Arena *arena = &a->lightbar_arena;
    LightbarConfig *c = &a->lightbar.automation;
    if (!a->has_lightbar || is_blank(process)) return false;
    LightbarAppRule rule = {.process = str_trim(arena, process), .preset = str_dup(arena, preset), .enabled = true};
    c->rules = list_with_room(arena, c->rules, c->rule_count, sizeof rule);
    c->rules[c->rule_count++] = rule;
    send_bar_automation(a);
    return true;
}
void app_lightbar_rule_remove(App *a, size_t rule) {
    LightbarConfig *c = &a->lightbar.automation;
    if (rule >= c->rule_count) return;
    list_remove(c->rules, &c->rule_count, rule, sizeof *c->rules);
    send_bar_automation(a);
}

void app_lightbar_night_slot_add(App *a, const char *preset) {
    enum { MOST_SLOTS = 10 };
    Arena *arena = &a->lightbar_arena;
    LightbarConfig *c = &a->lightbar.automation;
    if (!a->has_lightbar || c->slot_count >= MOST_SLOTS) return;
    LightbarSlot slot = {.start_hour = 22, .end_hour = 6, .preset = str_dup(arena, preset), .enabled = true};
    c->slots = list_with_room(arena, c->slots, c->slot_count, sizeof slot);
    c->slots[c->slot_count++] = slot;
    send_bar_automation(a);
}
void app_lightbar_slot_remove(App *a, size_t slot) {
    LightbarConfig *c = &a->lightbar.automation;
    if (slot >= c->slot_count) return;
    list_remove(c->slots, &c->slot_count, slot, sizeof *c->slots);
    send_bar_automation(a);
}

// ---------------------------------------------------------------- undo

static void restore_deleted_profile(App *a) {
    Command c = {.kind = CMD_PROFILE_RESTORE, .monitor = a->active};
    Profile *copy = c.data = NEW(&c.arena, Profile);
    *copy = profile_copy(&c.arena, &a->undo_profile);
    commands_push(c);
    app_message(a, false, "Restored profile \"%s\"", a->undo_profile.name);
}

void app_undo(App *a) {
    UndoKind undo = a->toast.visible ? a->toast.undo : UNDO_NONE;
    a->toast.undo = UNDO_NONE;
    switch (undo) {
    case UNDO_NONE: break;
    case UNDO_PROFILE: restore_deleted_profile(a); break;
    case UNDO_SCHEDULE:
        a->schedule = schedule_copy(&a->schedule_arena, &a->undo_schedule);
        send_schedule(a);
        app_message(a, false, "Restored schedule");
        break;
    case UNDO_APPSYNC:
        a->appsync = appsync_copy(&a->appsync_arena, &a->undo_appsync);
        send_appsync(a);
        app_message(a, false, "Restored AppSync rules");
        break;
    case UNDO_HOTKEYS:
        a->hotkeys = a->undo_hotkeys;
        app_hotkeys_changed(a);
        app_message(a, false, "Restored hotkey bindings");
        break;
    }
}
