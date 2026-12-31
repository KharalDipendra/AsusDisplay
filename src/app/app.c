// The only file that connects the views: it gives each its events, does what several of them have a
// part in, and starts and ends it all.
#include "app.h"
#include "base/clock.h"
#include "base/text.h"
#include "desktop/clipboard.h"
#include "desktop/overlay.h"
#include "desktop/window.h"
#include "gamepad_remote.h"
#include "look.h"
#include "monitor_rows.h"
#include "monitors_edit.h"
#include "service/server.h"
#include "service/service.h"
#include "system/autostart.h"

// ---- what follows from what the views know

// Whether enough is known to say that a page does not exist. Until then a page that was asked for
// stays open.
static bool is_known_to_exist_or_not(const App *a, Page page) {
    const MonitorView *m = monitors_active(&a->monitors);
    bool is_read = m && m->is_read;
    if (page == PAGE_LIGHTBAR) return a->lightbar.is_known;
    if (page == PAGE_PROART) return is_read && a->dial.is_known;
    return is_read;
}

static void find_pages(App *a) {
    a->pages = pages_there_are(monitors_active(&a->monitors), a->lightbar.bar, a->dial.info);
    if (!app_has_page(a, a->page) && is_known_to_exist_or_not(a, a->page)) a->page = PAGE_PICTURE;
}

// The question was about the monitor on screen.
static void drop_old_question(App *a) {
    const MonitorView *m = monitors_active(&a->monitors);
    if (!m || m->info.handle != a->question.monitor) a->question.is_shown = false;
}

static void darken(App *a, Rect screen) {
    const Rect *old = &a->veil;
    if (screen.x == old->x && screen.y == old->y && screen.w == old->w && screen.h == old->h)
        return;
    a->veil = screen;
    overlay_target_mode(screen.w ? &screen : NULL);
}

// After anything that changed what the views know.
static void refresh(App *a) {
    const MonitorView *m = monitors_active(&a->monitors);
    find_pages(a);
    drop_old_question(a);
    a->palette = palette_for(a->preferences.theme, m);
    darken(a, a->preferences.target_mode ? screen_to_darken(&a->computer, m) : (Rect){0});
    a->redraw = true;
}

// ---- taking in events

// The person chose another language in the monitor's own menu.
static void follow_language(App *a) {
    const Row *r = monitors_row(&a->monitors, SETTING_LANGUAGE);
    if (!r || !a->preferences.sync_osd_language) return;
    const Choice *choice = choice_with_value(r->state.setting, r->state.now.value);
    if (!choice) return;
    // Monitors speak two kinds of Portuguese, the app has one.
    bool is_portuguese = str_eq(choice->name, "pt-br");
    language_from_id(is_portuguese ? "pt-pt" : choice->name, &a->preferences.language);
}

// The program was started a second time. `tab` is NO_MONITOR when none was asked for.
static void show_as_asked(App *a, int tab, const char *page) {
    const MonitorsView *v = &a->monitors;
    Page wanted;
    if (tab >= 0 && (size_t)tab < v->count) app_show_monitor(a, v->present[tab]);
    if (page_named(page, &wanted)) app_show_page(a, wanted);
    a->show_window = true;
}

static void take(App *a, Event *e) {
    switch (e->kind) {
    case EVENT_SETTINGS:
        monitors_take(&a->monitors, e);
        if (e->settings.is_all && e->monitor == a->monitors.active) follow_language(a);
        break;
    case EVENT_MONITORS:
    case EVENT_IDLE_DIMMED:
    case EVENT_LOST:
    case EVENT_EDIT_DONE:
    case EVENT_COMPARING:
    case EVENT_FIRMWARE:
    case EVENT_COLOR_REPORT: monitors_take(&a->monitors, e); break;
    case EVENT_PROFILES: profiles_take(&a->profiles, e); break;
    case EVENT_SCHEDULE: schedule_take(&a->schedule, e); break;
    case EVENT_PROGRAM_RULES:
    case EVENT_PROGRAMS: program_rules_take(&a->program_rules, e); break;
    case EVENT_BATTERY_OPTIONS: battery_take(&a->battery, e); break;
    case EVENT_LIGHTBAR:
    case EVENT_LIGHTBAR_RULES: lightbar_take(&a->lightbar, e); break;
    case EVENT_DIAL: dial_take(&a->dial, e); break;
    case EVENT_COMPUTER:
    case EVENT_COLOR_PROFILES: computer_take(&a->computer, e); break;
    case EVENT_UPDATE:
    case EVENT_UPDATE_CHECK_FAILED:
    case EVENT_UPDATE_PROGRESS:
    case EVENT_UPDATE_DONE:
    case EVENT_UPDATE_FAILED:
        app_say(a, update_take(&a->update, e));
        a->quit |= a->update.is_restarting;
        break;
    case EVENT_DEVICE_REPORT:
        clipboard_set(e->text);
        app_say(a, notice_done("Support report copied to the clipboard"));
        break;
    case EVENT_MESSAGE:
        app_say(a, e->message.is_error ? notice_error("%s", e->message.text)
                                       : notice_done("%s", e->message.text));
        break;
    case EVENT_SHOW: show_as_asked(a, e->show.monitor, e->show.page); break;
    case EVENT_MENU_KEYS: shortcut_keys_follow_menu(&a->shortcuts, e->menu_keys.on); break;
    case EVENT_READY_TO_QUIT: a->quit = true; break;
    }
}

void app_update(App *a) {
    Event e;
    bool is_news = false;
    while (!a->quit && event_take(&e)) {
        take(a, &e);
        arena_release(&e.arena);
        is_news = true;
    }
    if (is_news) refresh(a);
    u64 now = now_ms();
    a->redraw |= toast_tick(&a->toast, now);
    a->redraw |= monitors_tick(&a->monitors, now);
    if (a->leaving == LEAVING_REVERTING && now >= a->give_up_at) a->quit = true;
}

int app_next_timeout(const App *a) {
    u64 now = now_ms();
    u64 next = MIN(toast_next_tick(&a->toast), monitors_next_tick(&a->monitors));
    if (a->leaving == LEAVING_REVERTING) next = MIN(next, a->give_up_at);
    if (next == UINT64_MAX) return -1;
    return next > now ? (int)(next - now) : 0;
}

// ---- start and end

void app_start(App *a, const AppOptions *options) {
    Preferences preferences = preferences_load();
    Shortcuts shortcuts = shortcuts_load(preferences.shortcuts_enabled);
    *a = (App){
        .preferences = preferences,
        .saved_preferences = preferences,
        .monitors = {.active = MAX(options->monitor, 0), .is_searching = true},
        .program_rules = {.rules = {.default_mode = KEEP_MODE}},
        .computer = {.starts_at_sign_in = autostart_enabled()},
        .show_window = !options->hidden,
    };
    page_named(options->page, &a->page);
    refresh(a);
    service_start(&a->preferences, options->list_missing, desktop_wake);
    server_start();
    shortcut_keys_take(&a->shortcuts, &shortcuts);
    gamepad_enable(shortcuts.menu_gamepad);
}

void app_stop(App *a) {
    enum { PATIENCE_MS = 5000 };
    shortcut_keys_release(&a->shortcuts);
    gamepad_enable(false);
    darken(a, (Rect){0});
    if (a->leaving != LEAVING_REVERTING) monitors_end_comparing(&a->monitors);
    // First, so that a start in the meantime opens a new app and doesn't leave it to this one.
    server_stop();
    service_stop(PATIENCE_MS);
    monitors_release(&a->monitors);
    profiles_release(&a->profiles);
    schedule_release(&a->schedule);
    program_rules_release(&a->program_rules);
    lightbar_release(&a->lightbar);
    dial_release(&a->dial);
    computer_release(&a->computer);
    update_release(&a->update);
    *a = (App){.quit = true};
}

void app_window_shown(App *a, bool open) {
    a->window_is_open = open;
    a->show_window = false;
    a->redraw = true;
    if (!open) {
        // It opens again on the first page, without an old question.
        app_dismiss(a);
        a->page = PAGE_PICTURE;
    } else if (!a->program_rules.program_count) {
        // Takes a while, and only the window needs it.
        program_rules_ask_programs();
    }
}

// ---- messages and what they undo

void app_say(App *a, Notice notice) {
    if (!notice.kind) return;
    toast_show(&a->toast, &notice, now_ms());
    a->redraw = true;
}

void app_undo(App *a) {
    switch (a->toast.notice.undo) {
    case UNDO_NOTHING: break;
    case UNDO_DELETED_PROFILE: app_say(a, profiles_restore(&a->profiles)); break;
    case UNDO_SCHEDULE_ENTRY: app_say(a, schedule_restore(&a->schedule)); break;
    case UNDO_PROGRAM_RULE: app_say(a, program_rules_restore(&a->program_rules)); break;
    case UNDO_SHORTCUTS:
        app_set_shortcuts(a, &a->shortcuts.before);
        app_say(a, notice_done("Restored hotkey bindings"));
        break;
    }
}

// ---- what is on screen

void app_show_page(App *a, Page page) {
    a->page = page;
    refresh(a);
}

void app_show_monitor(App *a, MonitorHandle monitor) {
    monitors_show(&a->monitors, monitor);
    refresh(a);
}

// ---- changing a setting

static void edit(App *a, SettingId id, u16 value, bool keep) {
    MonitorsView *v = &a->monitors;
    if (id == SETTING_BRIGHTNESS && a->preferences.sync_brightness)
        monitors_edit_all_brightness(v, value, keep);
    else
        monitors_edit(v, v->active, (Edit){.id = id, .amount = value}, keep);
}

void app_edit(App *a, SettingId id, u16 value) {
    const Row *r = monitors_row(&a->monitors, id);
    if (r && r->state.setting->flags & ASKS_FIRST)
        a->question = question_about(a->monitors.active, r->state.setting, value);
    else
        edit(a, id, value, false);
}

void app_edit_and_keep(App *a, SettingId id, u16 value) {
    edit(a, id, value, true);
}

void app_revert(App *a, SettingId id) {
    const Row *r = monitors_row(&a->monitors, id);
    if (r && r->state.has_base) edit(a, id, r->state.base, false);
}

void app_go_ahead(App *a) {
    const Question *q = &a->question;
    if (!q->is_shown) return;
    a->question.is_shown = false;
    monitors_edit(&a->monitors, q->monitor, (Edit){.id = q->id, .amount = q->value, .force = true},
                  false);
}

void app_dismiss(App *a) {
    a->question.is_shown = false;
    if (a->leaving == LEAVING_ASKED) a->leaving = LEAVING_NOT;
}

// ---- preferences and shortcuts

void app_set_preferences(App *a, const Preferences *new) {
    Err err;
    a->preferences = *new;
    refresh(a);
    if (preferences_are_same(new, &a->saved_preferences)) return;
    a->saved_preferences = *new;
    if (!preferences_save(new, &err))
        app_say(a, notice_error("Couldn't save settings: %s", err.msg));
    request_send((Request){.kind = REQUEST_PREFERENCES, .preferences = *new});
}

void app_set_shortcuts(App *a, const Shortcuts *new) {
    Err err;
    if (!shortcuts_save(new, &err)) app_say(a, notice_error("Couldn't save hotkeys: %s", err.msg));
    shortcut_keys_take(&a->shortcuts, new);
    gamepad_enable(new->menu_gamepad);
    // Version 1.2 looks for it there.
    Preferences preferences = a->preferences;
    preferences.shortcuts_enabled = new->enabled;
    app_set_preferences(a, &preferences);
}

void app_reset_shortcuts(App *a) {
    Shortcuts new = shortcuts_defaults();
    a->shortcuts.before = a->shortcuts.wanted;
    new.enabled = a->shortcuts.wanted.enabled;
    app_set_shortcuts(a, &new);
    app_say(a, notice_with_undo(UNDO_SHORTCUTS, "Reset hotkeys to defaults"));
}

void app_set_language(App *a, Language language) {
    Preferences new = a->preferences;
    new.language = language;
    app_set_preferences(a, &new);
    const Row *r = monitors_row(&a->monitors, SETTING_LANGUAGE);
    if (!r || !new.sync_osd_language) return;
    const Choice *choice = choice_named(r->state.setting, language_id(language));
    if (choice) app_edit(a, SETTING_LANGUAGE, choice->value);
}

// ---- leaving

// Saved values are only compared with changed ones, so there are some while that goes on.
static bool has_changes(const MonitorsView *v) {
    for (size_t i = 0; i < v->count; i++) {
        const MonitorView *m = v->at[v->present[i]];
        if (m->is_comparing || monitor_changes(v, m)) return true;
    }
    return false;
}

void app_leave(App *a) {
    if (!has_changes(&a->monitors)) {
        a->quit = true;
        return;
    }
    if (a->leaving == LEAVING_NOT) a->leaving = LEAVING_ASKED;
    a->show_window = true;
    a->redraw = true;
}

// The program ends when the service says that it is done, or when that takes too long.
void app_leave_and_revert(App *a) {
    // Two monitors with everything changed and the slowest timing take about ten seconds.
    enum { PATIENCE_MS = 30000 };
    a->leaving = LEAVING_REVERTING;
    a->give_up_at = now_ms() + PATIENCE_MS;
    request_send((Request){.kind = REQUEST_REVERT_AND_QUIT});
}

void app_leave_and_keep(App *a) {
    a->quit = true;
}
