// The two queues between the app and the thread that owns the hardware. The app sends a Request,
// the service answers with any number of Events. This is the only memory the two share.
//
// Both messages are tagged unions: `kind` says which member counts. What a message points to lives
// in the message's own arena, which goes with it: whoever sends one gives the arena away, and
// whoever takes one releases it.
//
// Every request has a number, and an event says up to which number the service had got. While a
// slider moves, the app ignores answers older than its latest request. It would jump back
// otherwise.
#pragma once
#include "gadgets/dial.h"
#include "monitor/battery_care.h"
#include "monitor/codes.h"
#include "monitor/monitor.h"
#include "online/color_report.h"
#include "online/firmware.h"
#include "online/update.h"
#include "saved/lightbar_presets.h"
#include "saved/lightbar_rules.h"
#include "saved/preferences.h"
#include "saved/profiles.h"
#include "saved/program_rules.h"
#include "saved/schedule.h"
#include "saved/shortcuts.h"
#include "system/displays.h"
#include "system/programs.h"
#include "system/theme.h"

// Stands for one monitor for as long as the program runs, also while it is unplugged.
typedef int MonitorHandle;
enum { NO_MONITOR = -1 };

// ---- requests

typedef enum {
    // Puts back what was only for the time being, and ends the thread.
    REQUEST_STOP,
    REQUEST_PREFERENCES,

    // Monitors. All but the first two are about `monitor`, unless they say otherwise.
    REQUEST_FIND_MONITORS,
    REQUEST_CHECK_DISPLAYS,
    REQUEST_READ,
    // It is the one on screen now.
    REQUEST_SHOWN,
    REQUEST_EDIT,
    REQUEST_SHORTCUT,
    // The monitor's own menu, which is open on one of them at most: closes it where it is open, or
    // opens it on the one on screen.
    REQUEST_TOGGLE_MENU,
    // Goes to the menu that is open, or to the one on screen when the program knows of none.
    REQUEST_MENU_KEY,
    REQUEST_COMPARE,
    REQUEST_KEEP,
    REQUEST_REVERT,
    REQUEST_REVERT_AND_QUIT,
    REQUEST_DEVICE_REPORT,
    REQUEST_CHECK_FIRMWARE,
    REQUEST_DOWNLOAD_FIRMWARE,
    REQUEST_COLOR_REPORT,
    REQUEST_CALIBRATE,

    // Profiles. The first two are about `monitor`.
    REQUEST_SAVE_PROFILE,
    REQUEST_APPLY_PROFILE,
    REQUEST_DELETE_PROFILE,
    REQUEST_RESTORE_PROFILE,
    REQUEST_EXPORT_PROFILE,
    REQUEST_IMPORT_PROFILE,

    // What runs by itself.
    REQUEST_PROGRAM_RULES,
    REQUEST_SCHEDULE,
    REQUEST_BATTERY_OPTIONS,
    REQUEST_LIST_PROGRAMS,

    // Light bar and dial.
    REQUEST_FIND_LIGHTBAR,
    REQUEST_LIGHTBAR_POWER,
    REQUEST_LIGHTBAR_BRIGHTNESS,
    REQUEST_LIGHTBAR_FRONT,
    REQUEST_LIGHTBAR_GLOW,
    REQUEST_APPLY_LIGHTBAR_PRESET,
    REQUEST_SAVE_LIGHTBAR_PRESET,
    REQUEST_RESET_LIGHTBAR_PRESET,
    REQUEST_LIGHTBAR_RULES,
    REQUEST_FIND_DIAL,
    REQUEST_DIAL_MODE,
    REQUEST_DIAL_VIBRATION,

    // The computer. The second and third are about `monitor`.
    REQUEST_READ_COMPUTER,
    REQUEST_HDR,
    REQUEST_ROTATE,
    REQUEST_TASKBAR,
    REQUEST_THEME,
    REQUEST_LIST_COLOR_PROFILES,
    REQUEST_INSTALL_COLOR_PROFILE,

    // A new version of this program.
    REQUEST_CHECK_UPDATE,
    REQUEST_INSTALL_UPDATE,

    // The command-line tool wants something.
    REQUEST_CALL,
} RequestKind;

// A question of the command-line tool (server.h).
typedef struct Call Call;

typedef struct {
    RequestKind kind;
    // Given by request_send().
    u32 number;
    MonitorHandle monitor;
    Arena arena;
    union {
        Preferences preferences;
        struct {
            Edit edit;
            // The new value is what "Revert" goes back to from now on.
            bool keep;
        } edit;
        struct {
            ShortcutId id;
            // Goes to the monitor under the mouse instead of `monitor`.
            bool under_mouse;
        } shortcut;
        MenuKey menu_key;
        struct {
            // Show the saved values, or the edited ones again.
            bool on;
        } compare;
        struct {
            const char *url, *folder;
        } download_firmware;
        struct {
            const char *name;
            // For REQUEST_APPLY_PROFILE, as in `edit`.
            bool keep;
        } profile;
        Profile *restore_profile;
        struct {
            const char *name, *path;
            bool for_displaywidget;
        } export_profile;
        struct {
            const char *path;
        } import_profile, install_color_profile;
        ProgramRules program_rules;
        Schedule schedule;
        BatteryOptions battery_options;
        struct {
            bool on;
        } lightbar_power, dial_vibration, hdr, taskbar;
        struct {
            u8 percent;
        } lightbar_brightness;
        struct {
            bool on;
            u8 brightness;
            u16 kelvin;
        } lightbar_front;
        struct {
            bool on;
            Glow glow;
            u8 r, g, b;
        } lightbar_glow;
        struct {
            const char *name;
        } lightbar_preset;
        LightbarRules lightbar_rules;
        DialMode dial_mode;
        struct {
            u16 degrees;
        } rotate;
        OsThemes theme;
        struct {
            // Also say so when there is nothing new.
            bool by_hand;
        } check_update;
        UpdateInfo install_update;
        Call *call;
    };
} Request;

// From any thread. Wakes the service and returns the request's number: 0 when the service does not
// run. A slider move replaces the one that still waits, unless something in between depends on the
// order.
u32 request_send(Request r);

// ---- events

// One setting of a monitor as the service last saw it.
typedef struct {
    const Setting *setting;
    // Not LACK_NOTHING only with --all-vcp. `now` means nothing then.
    Lack lack;
    Reading now;
    // Which of its choices this monitor has, by their place in setting->choices.
    u64 offered[2];
    // What "Revert" goes back to, for settings that take part in it.
    bool has_base;
    u16 base;
} SettingState;

typedef struct {
    MonitorHandle handle;
    const char *id;
    // NULL when unknown.
    const char *connector, *serial;
    Model model;
} MonitorInfo;

typedef struct {
    // They all show the same.
    size_t count;
    LightbarState state;
    LightbarPresets presets;
    // NULL when the light is none of the presets.
    const char *active_preset;
} LightbarInfo;

typedef struct {
    OsDisplay *displays;
    size_t display_count;
    OsThemes themes;
    bool has_taskbar, taskbar_hides;
} ComputerInfo;

typedef enum {
    // Monitors. All but the first two are about `monitor`.
    EVENT_MONITORS,
    EVENT_IDLE_DIMMED,
    EVENT_SETTINGS,
    // It stopped answering.
    EVENT_LOST,
    // An edit that the app sent is over, whether it worked or not. What it changed was told before.
    EVENT_EDIT_DONE,
    EVENT_COMPARING,
    EVENT_FIRMWARE,
    EVENT_COLOR_REPORT,
    EVENT_DEVICE_REPORT,
    EVENT_READY_TO_QUIT,

    EVENT_PROFILES,
    EVENT_PROGRAM_RULES,
    EVENT_SCHEDULE,
    EVENT_BATTERY_OPTIONS,
    EVENT_PROGRAMS,
    EVENT_LIGHTBAR,
    EVENT_LIGHTBAR_RULES,
    EVENT_DIAL,
    EVENT_COMPUTER,
    EVENT_COLOR_PROFILES,

    EVENT_UPDATE,
    EVENT_UPDATE_CHECK_FAILED,
    EVENT_UPDATE_PROGRESS,
    EVENT_UPDATE_DONE,
    EVENT_UPDATE_FAILED,

    // A sentence for the user.
    EVENT_MESSAGE,
    // The app was started a second time.
    EVENT_SHOW,
    // Whether the keys that work the monitor's own menu are needed: the shortcut opened one, and it
    // is not closed yet.
    EVENT_MENU_KEYS,
} EventKind;

typedef struct {
    EventKind kind;
    // The service had seen the requests up to this number.
    u32 answers;
    MonitorHandle monitor;
    Arena arena;
    union {
        struct {
            MonitorInfo *at;
            size_t count;
            // What to try when there is none. May be NULL.
            const char *hint;
        } monitors;
        struct {
            bool on;
        } idle_dimmed, comparing;
        struct {
            SettingState *at;
            size_t count;
            // These are all there are. Otherwise the others stay as they were.
            bool is_all;
            // The first ones after another picture mode, when the monitor has settled in it.
            bool is_new_mode;
        } settings;
        struct {
            // What to try. May be NULL.
            const char *hint;
        } lost;
        struct {
            SettingId id;
        } edit_done;
        FirmwareCheck firmware;
        ColorReport *color_report;
        Profiles profiles;
        struct {
            ProgramRules rules;
            // The name of the rule in effect, or NULL.
            const char *active;
        } program_rules;
        struct {
            Schedule schedule;
            // The entry in effect, "Night (22:00)", or NULL.
            const char *active;
        } schedule;
        BatteryOptions battery_options;
        struct {
            InstalledApp *at;
            size_t count;
        } programs;
        // NULL when there is none.
        LightbarInfo *lightbar;
        LightbarRules lightbar_rules;
        DialInfo *dial;
        ComputerInfo computer;
        struct {
            // Their paths.
            const char *const *at;
            size_t count;
        } color_profiles;
        struct {
            UpdateInfo info;
            bool by_hand;
        } update;
        UpdateOutcome update_done;
        struct {
            const char *text;
            bool is_error;
        } message;
        struct {
            // The parts of the command line; NO_MONITOR and NULL when not given. The monitor goes
            // by its place on screen, because the person who asks knows no handles.
            int monitor;
            const char *page;
        } show;
        struct {
            bool on;
        } menu_keys;
        // The rest have one text.
        const char *text;
    };
} Event;

// From any thread. Fills in `answers` and wakes the main loop.
void event_send(Event e);
void event_message(bool is_error, const char *fmt, ...) PRINTF(2, 3);
// False when none waits.
bool event_take(Event *out);

// ---- for the service

// `wake` is called for each event, from the thread that sends it: the app waits for more than this
// queue. It must not send or take anything itself.
void channel_open(void (*wake)(void));
// Drops what waits, and everything sent from now on.
void channel_close(void);
// Waits up to `timeout_ms` for a request, not at all when that is 0, and takes it. False when none
// is there, which may be before the time is up.
bool request_take(Request *out, u32 timeout_ms);
// Looks at the next one without taking it. What it points to is not for use.
bool request_peek(Request *out);
// Takes the next one if it still is the one that was looked at.
bool request_take_if(u32 number, Request *out);
// Something waits that makes it useless to read the rest of this monitor.
bool request_waits_to_interrupt(MonitorHandle monitor);
bool request_waits_to_stop(void);
// A newer value for this setting waits.
bool request_waits_for_edit(MonitorHandle monitor, SettingId id);
