// What the app knows and what a person can do in it. No window, no pixels: pages read `App` and call the functions below.
//
//   * One App for the whole program. It belongs to the main thread; nobody else touches it.
//   * Monitors and USB devices belong to one worker thread (worker.h). An action queues a command for it and shows the
//     expected result at once. The worker answers with what the monitor really did, and that is what stays on screen.
//   * Everything a page needs is in the structs here. Read it while drawing, do not keep pointers to it: strings and lists
//     are replaced by the next app_update() or action.
//   * Whatever changes something visible sets `dirty`, so the main loop knows that it has to draw again.
//
// The main loop:
//   app_start(&app, &options);
//   while (!app.quit && desktop_next_event(&event, app_next_timeout(&app))) {
//       ... pass EV_HOTKEY to app_hotkey(), EV_DISPLAYS and EV_RESUME to app_displays_changed(), input to the pages ...
//       app_update(&app);
//       if (app.show_window) { ... }
//       if (app.tray_changed) { ... }
//       if (app.dirty) { ... draw ... }
//   }
//   app_stop(&app);
#pragma once
#include "../automation/appsync.h"
#include "../automation/hotkeys.h"
#include "../automation/profiles.h"
#include "../automation/schedule.h"
#include "../device/color_report.h"
#include "../device/dial.h"
#include "../device/firmware.h"
#include "../device/lightbar.h"
#include "../device/monitor.h"
#include "../device/zenscreen.h"
#include "../platform/os_controls.h"
#include "../update/update.h"
#include "icons.h"
#include "settings.h"

// ---------------------------------------------------------------- pages

typedef enum {
    // Of a monitor.
    PAGE_PICTURE, PAGE_COLOR, PAGE_GAMING, PAGE_OLED, PAGE_SPATIAL, PAGE_INPUTS, PAGE_PROART, PAGE_ZENSCREEN, PAGE_SYSTEM,
    // Of the app.
    PAGE_PROFILES, PAGE_HOTKEYS, PAGE_LIGHTBAR, PAGE_SETTINGS,
    PAGE_COUNT
} Page;

// ---------------------------------------------------------------- one setting of a monitor

typedef enum {
    LOCK_NONE,
    LOCK_OS_HDR,         // the system sends HDR
    LOCK_NO_HDR_SIGNAL,
    LOCK_COLOR_TEMP,     // red, green and blue need Color Temperature set to User; the page offers a button for that
    LOCK_PICTURE_MODE,
    LOCK_UNAVAILABLE,
    LOCK_OTHER,
} LockKind;

enum { MAX_CHOICES = 128 };          // of one setting

typedef struct {
    Feature def;                 // key, label, group, kind, note, force and the list of all choices
    u16 current, max;
    bool on;                     // toggles
    bool supported;              // false only with --all-vcp: shown, but not usable; `lock_text` says why
    bool undoable;               // its value may become a baseline: not locked, not an action, not a setting undo leaves alone
    const char *selected;        // name of the active choice; NULL if none
    char text[96];               // the value in words: "50 / 100", "Racing", "6500 K"
    LockKind lock;
    char lock_text[160];         // the reason, ready to show
    u64 offered[MAX_CHOICES / 64];  // which of def.choices this monitor has; see feature_choices()
    // A change on its way to the monitor.
    u32 pending_seq;             // 0 = none
    u64 pending_since;
} FeatureState;

// The value "Revert" goes back to.
typedef struct { const char *key; Kind kind; u16 number; bool on; const char *choice; } Baseline;

// The choices to offer, in order. Returns how many.
size_t feature_choices(const FeatureState *f, const Choice *out[MAX_CHOICES]);
const Choice *feature_choice_named(const FeatureState *f, const char *name);  // NULL if there is none
// True when `text` is not simply "current / max" (nits, Kelvin, percent): show the text then, not the number.
bool feature_has_scaled_text(const FeatureState *f);
static inline bool feature_locked(const FeatureState *f) { return f->lock != LOCK_NONE; }

// ---------------------------------------------------------------- one monitor

typedef struct {
    const char *id, *model;
    const char *connector;       // "" if unknown
    const char *serial;          // NULL if unknown
    ProductLine line;
    bool is_oled, is_dock, is_self_calibrating;

    bool loaded;                 // the settings were read; until then a page says "Reading settings from ..."
    bool failed;                 // it stopped answering, whether loaded or not
    FeatureState *features;      // in display order
    size_t feature_count;
    bool reloading_mode;         // the picture mode changed and its settings are being read again
    bool comparing;              // showing the saved settings instead of the edited ones

    const FirmwareCheck *firmware;  // NULL until checked
    const ColorReport *report;   // ProArt factory report; NULL until fetched

    // Kept by app.c.
    Baseline *baselines;
    size_t baseline_count;
    bool footer_active, footer_linger, footer_no_linger;
    Arena features_arena, baselines_arena, firmware_arena, report_arena;
} AppMonitor;

// ---------------------------------------------------------------- everything else on screen

typedef struct {
    LightbarState state;
    size_t count;                // devices found; they all show the same
    LightbarPresets presets;
    LightbarConfig automation;
    const char *active_preset;   // NULL if none
} LightbarView;

typedef enum { UNDO_NONE, UNDO_PROFILE, UNDO_SCHEDULE, UNDO_APPSYNC, UNDO_HOTKEYS } UndoKind;
typedef struct { bool visible, is_error; UndoKind undo; char message[640]; } Toast;  // an Undo button when undo is not UNDO_NONE

// The question asked before a setting that interrupts the picture (power off, reset, pixel cleaning, ...).
typedef struct { bool visible; const char *key; char input[64], title[160], body[320], confirm_label[96]; } Confirm;

typedef enum { QUIT_NONE, QUIT_ASK, QUIT_REVERTING } QuitDialog;  // Cancel, Revert & Quit, Keep & Quit

typedef struct {
    bool dirty;                  // something visible changed
    bool tray_changed;           // the tray menu or its tooltip needs an update
    bool show_window;            // bring the window to the front, or open it
    bool quit;                   // leave the main loop
    bool window_visible;         // set through app_window_shown()

    Settings settings;
    bool autostart;

    AppMonitor *monitors;
    size_t monitor_count, active;
    bool scanning;               // looking for monitors
    char discovery_hint[512];    // what to try when none was found or one stopped answering; empty if nothing useful
    bool idle_dimmed;

    Page page;
    u32 visible_pages;           // one bit per page; see page_visible()

    bool lightbar_loaded, has_lightbar;
    LightbarView lightbar;
    bool dial_loaded, has_dial;
    DialInfo dial;

    Profiles profiles;
    Schedule schedule;
    const char *schedule_active;  // "Night (22:00)"; NULL if none
    AppSync appsync;
    const char *appsync_match;   // name of the rule in effect; NULL if none
    InstalledApp *installed_apps;
    size_t installed_app_count;
    Hotkeys hotkeys;
    ZenConfig zenscreen;

    const char *const *icc_profiles;  // full paths
    size_t icc_count;
    OsDisplay *os_displays;
    size_t os_display_count;
    OsThemes os_themes;
    bool has_taskbar, taskbar_autohide;

    bool has_update;             // `update` is filled in; look at update.available
    UpdateInfo update;
    bool update_checking;
    char update_applying[160];   // progress text; empty when nothing is being installed

    Toast toast;
    Confirm confirm;
    QuitDialog quit_dialog;

    // Kept by app.c.
    Settings sent_settings;      // what the file and the worker have
    char update_dismissed[64];
    u32 seq_appsync, seq_schedule, seq_zenscreen, seq_lightbar, seq_lightbar_auto;
    u64 toast_until, linger_until, badge_at, next_id;
    Arena monitors_arena, lightbar_arena, profiles_arena, schedule_arena, appsync_arena, apps_arena, icc_arena, os_arena,
          update_arena, undo_arena;
    Profile undo_profile;
    Schedule undo_schedule;
    AppSync undo_appsync;
    Hotkeys undo_hotkeys;
} App;

// ---------------------------------------------------------------- running

typedef struct {
    bool hidden;                 // --tray: start without a window
    bool all_vcp;                // --all-vcp: also list the settings a monitor does not have
    int monitor;                 // tab to open; -1 for the first
    const char *page;            // page to open; NULL for the first
} AppOptions;

void app_start(App *a, const AppOptions *o);     // loads the settings and starts the worker, shortcuts, gamepad and local server
void app_update(App *a);                         // takes in what the worker reported and runs the timers; call it after every event
int app_next_timeout(const App *a);              // milliseconds until app_update() has something to do; -1 = only when woken
void app_stop(App *a);                           // waits for the worker to put things back and ends all threads

void app_window_shown(App *a, bool visible);     // the window was opened or closed; closing it leaves the app in the tray
void app_displays_changed(App *a);               // the system says a monitor came or went, or the computer woke up
void app_hotkey(App *a, int id);                 // EV_HOTKEY

// Leaves right away, or asks first when settings were changed and not kept (then show_window is set).
void app_request_quit(App *a);
void app_quit_cancel(App *a);
void app_quit_revert(App *a);
void app_quit_keep(App *a);

// ---------------------------------------------------------------- navigation

const char *page_label(Page p, Language l);
Icon page_icon(Page p);
bool page_is_monitor_page(Page p);               // listed under "Active Monitor" rather than "App"
bool page_parse(const char *name, Page *out);
Page feature_page(const Feature *f);
const char *feature_section(const Feature *f);   // heading of the card it goes in
bool feature_hidden(const Feature *f);           // never on a page
static inline bool page_visible(const App *a, Page p) { return a->visible_pages >> p & 1; }
void app_show_page(App *a, Page p);

// ---------------------------------------------------------------- reading the state

AppMonitor *app_monitor(App *a);                 // the active one; NULL when there is none
const FeatureState *app_feature(const App *a, const char *key);  // of the active monitor; NULL when missing or unsupported
const OsDisplay *app_os_display(const App *a);   // what the system knows about the active monitor; NULL if unknown
bool feature_pending(const FeatureState *f);     // show "Syncing…": sent, but not answered for a while
bool app_feature_changed(const App *a, size_t monitor, const FeatureState *f);  // differs from the baseline
bool app_feature_undoable(const App *a, size_t monitor, const char *key);       // takes part in undo, changed or not
size_t app_changed_count(const App *a, size_t monitor);
bool app_footer_visible(const App *a, size_t monitor);  // the bar with "Revert all" and "Keep"
char *app_changes_summary(const App *a, Arena *t);      // "PG32UCDM (2 changes), VG27AQ (1 change)"
char *app_monitor_label(const App *a, size_t monitor, Arena *t);  // the model, with a number when there are two alike
char *app_monitor_meta(const App *a, size_t monitor, Arena *t);   // "OLED · DP-1"; may be empty
bool app_update_banner(const App *a);            // a newer version that was not dismissed
bool same_display_id(const char *a, const char *b);

// ---------------------------------------------------------------- monitors

void app_rescan(App *a);
void app_select_monitor(App *a, size_t monitor);
void app_identify(App *a);                       // shows a big number on every screen (Windows)

// Changes a setting of the active monitor: a number, "on"/"off" or the name of a choice. Settings that interrupt the picture
// ask first: `confirm` is filled in, and app_confirm() goes ahead.
void app_set(App *a, const char *key, const char *input);
void app_set_number(App *a, const char *key, u16 value);
void app_confirm(App *a);
void app_dismiss(App *a);                        // Escape: closes the confirmation and the quit question
// The same without asking, and it becomes the new baseline: for the tray, where nothing can be kept or reverted.
void app_set_and_keep(App *a, const char *key, const char *input);
void app_step_brightness(App *a, int delta);     // raw steps, not percent
void app_standby(App *a);
void app_osd_key(App *a, u16 op);                // on-screen menu remote, for shortcuts and gamepads

void app_revert(App *a, const char *key);        // one setting back to its baseline
void app_revert_all(App *a);
void app_keep_all(App *a);
void app_compare(App *a, bool show_saved);

void app_support_report(App *a);                 // copies it to the clipboard
void app_check_firmware(App *a);
void app_download_firmware(const char *url, const char *folder);

// ---------------------------------------------------------------- profiles, schedule, automatic picture mode

// `target` below is "profile:NAME", "bright:PERCENT" (schedule) or "mode:RAW" (automatic picture mode).
bool app_save_profile(App *a, const char *name);  // false when the name is empty
void app_apply_profile(App *a, const char *name, bool keep);  // keep: becomes the baseline (tray)
void app_delete_profile(App *a, const char *name);
void app_export_profile(App *a, const char *name, const char *path, bool displaywidget_format);
void app_import_profile(App *a, const char *path);

void app_schedule_enable(App *a, bool on);
void app_schedule_monitor(App *a, const char *model);  // "all" or a model
bool app_schedule_add(App *a, u8 hour, u8 minute, const char *target);  // replaces the entry of that time
void app_schedule_entry_enable(App *a, size_t entry, bool on);
void app_schedule_remove(App *a, size_t entry);

void app_appsync_enable(App *a, bool on);
void app_appsync_monitor(App *a, const char *model);   // "active", "all" or a model
void app_appsync_default_mode(App *a, i32 mode);       // -1 leaves the picture alone when no app matches
void app_appsync_only_on_monitor(App *a, bool on);
bool app_appsync_add(App *a, const char *process, const char *target);  // false when something is missing: keep the text
void app_appsync_rule_enable(App *a, size_t rule, bool on);
void app_appsync_remove(App *a, size_t rule);

void app_undo(App *a);                           // the Undo button of the toast

// ---------------------------------------------------------------- shortcuts

// Change `a->hotkeys` in place (enabled, options, bindings), then call this: it saves and registers them.
void app_hotkeys_changed(App *a);
void app_hotkeys_reset(App *a);

// ---------------------------------------------------------------- light bar

void app_lightbar_power(App *a, bool on);        // both lights (tray)
void app_lightbar_brightness(App *a, u8 percent);
void app_lightbar_front(App *a, bool on, u8 brightness, u16 kelvin);
void app_lightbar_rgb(App *a, bool on, Effect effect, u8 r, u8 g, u8 b);
void app_lightbar_preset_apply(App *a, const char *name);
void app_lightbar_preset_save(App *a, const char *name);   // stores the current light under that name
void app_lightbar_preset_reset(App *a, const char *name);
void app_lightbar_auto_mode(App *a, LightbarAuto mode);
void app_lightbar_auto_off(App *a, LightbarAutoOff off);
bool app_lightbar_rule_add(App *a, const char *process, const char *preset);
void app_lightbar_rule_remove(App *a, size_t rule);
void app_lightbar_night_slot_add(App *a, const char *preset);  // 22:00 to 06:00
void app_lightbar_slot_remove(App *a, size_t slot);

// ---------------------------------------------------------------- ProArt, ZenScreen, operating system

void app_fetch_color_report(App *a);
void app_save_color_report(App *a, const char *serial, const char *path);
void app_refresh_icc(App *a);
void app_install_icc(App *a, const char *path);
void app_launch_calibration(App *a);
void app_refresh_dial(App *a);
void app_dial_mode(App *a, DialMode mode);
void app_dial_vibration(App *a, bool on);

void app_zenscreen_changed(App *a);              // change `a->zenscreen` in place, then call this

void app_os_refresh(App *a);
void app_os_hdr(App *a, bool on);                // of the active monitor
void app_os_rotate(App *a, u16 degrees);
void app_os_taskbar_autohide(App *a, bool on);
void app_os_themes(App *a, bool system_light, bool app_light);

// ---------------------------------------------------------------- settings and updates

// Change `a->settings` in place, then call this: it saves them and passes on what the worker needs.
void app_settings_changed(App *a);
void app_set_language(App *a, Language l);       // also the monitor's own menu, when that is wanted
void app_set_autostart(App *a, bool on);

void app_check_update(App *a);
void app_apply_update(App *a);                   // installs `a->update`
void app_dismiss_update(App *a);

void app_message(App *a, bool is_error, const char *fmt, ...) PRINTF(3, 4);  // shows a toast
