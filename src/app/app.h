// The app: what it knows and what a person can do in it. No window and no pixels here.
//
// Each view below owns one subject and has a file of its own. A function that only reads takes
// `const`, a function that changes something takes the one view it changes, and no view knows
// another. What more than one of them has a part in goes through app.c, the only file that connects
// them: its functions, named app_..., are the ones that take the whole App to change it. A function
// that has something to tell the person returns a Notice, for app_say().
//
// Pages (app/pages) read all of it and change nothing themselves: they call these functions, and
// hand over a changed copy of the preferences and the like. Hardware belongs to the service, which
// answers each request with events; there is one App, and it belongs to the main thread. Do not
// keep pointers into a view: the next event or action may replace what they point to.
#pragma once
#include "battery_view.h"
#include "computer_view.h"
#include "dial_view.h"
#include "lightbar_view.h"
#include "monitors_view.h"
#include "navigation.h"
#include "notice.h"
#include "profiles_view.h"
#include "program_rules_view.h"
#include "question.h"
#include "schedule_view.h"
#include "shortcut_keys.h"
#include "update_view.h"
#include "ui/theme.h"

// Whether the changes that were not kept are to stay: asked before the program ends.
typedef enum { LEAVING_NOT, LEAVING_ASKED, LEAVING_REVERTING } Leaving;

typedef struct {
    MonitorsView monitors;
    ProfilesView profiles;
    ScheduleView schedule;
    ProgramRulesView program_rules;
    ShortcutKeys shortcuts;
    BatteryView battery;
    LightbarView lightbar;
    DialView dial;
    ComputerView computer;
    UpdateView update;

    Preferences preferences;
    // What the file and the service have.
    Preferences saved_preferences;

    // What lies over the page.
    Toast toast;
    Question question;
    Leaving leaving;
    // When not to wait for LEAVING_REVERTING any longer.
    u64 give_up_at;

    // What follows from the rest: app.c brings it up to date after each event and action.
    Page page;
    // One bit for each page there is.
    u32 pages;
    PaletteName palette;
    // The screen that target mode darkens. Its width is 0 for none.
    Rect veil;

    // For the main loop. Something changed that the window's own controls did not change; the
    // window should come to the front; the program should end.
    bool redraw, show_window, quit;
    bool window_is_open;
} App;

typedef struct {
    // Start without a window (--tray).
    bool hidden;
    // Also list the settings a monitor does not have (--all-vcp).
    bool list_missing;
    // Which one to show first: the place of its tab, from 0. NO_MONITOR and NULL when not given.
    int monitor;
    const char *page;
} AppOptions;

// ---- for the main loop

// Loads what is saved and starts the service, the shortcuts, the gamepad and the local server.
void app_start(App *a, const AppOptions *options);
// Takes in what the service told and does what is due. Call it after every event of the desktop.
void app_update(App *a);
// Milliseconds until app_update() has something to do, or -1.
int app_next_timeout(const App *a);
// Waits for the service to put things back and ends all threads.
void app_stop(App *a);
// It was opened, or closed: then the app goes on in the tray.
void app_window_shown(App *a, bool open);

// ---- what a person does that more than one view has a part in

// Does nothing for an empty notice.
void app_say(App *a, Notice notice);
// The Undo button of the message.
void app_undo(App *a);

void app_show_page(App *a, Page page);
static inline bool app_has_page(const App *a, Page page) {
    return a->pages >> page & 1;
}
void app_show_monitor(App *a, MonitorHandle monitor);

// About the active monitor, and about all when their brightness goes together. A setting that
// interrupts the picture is asked about first.
void app_edit(App *a, SettingId id, u16 value);
// Without a question, and it becomes what "Revert" goes back to: for the tray, where nothing can be
// kept or reverted.
void app_edit_and_keep(App *a, SettingId id, u16 value);
void app_revert(App *a, SettingId id);
// The answers to a question.
void app_go_ahead(App *a);
void app_dismiss(App *a);

// They save it and pass it on to all who need it.
void app_set_preferences(App *a, const Preferences *new);
void app_set_shortcuts(App *a, const Shortcuts *new);
void app_reset_shortcuts(App *a);
// Also the monitor's own menu, when that is wanted.
void app_set_language(App *a, Language language);

// Ends the program, or asks first when settings were changed and not kept.
void app_leave(App *a);
void app_leave_and_revert(App *a);
void app_leave_and_keep(App *a);
