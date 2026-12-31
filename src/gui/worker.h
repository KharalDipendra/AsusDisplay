// The worker thread and what goes between it and the app.
//
// The app pushes a Command, the worker answers with any number of WorkerEvents. Both are plain structs of a fixed size that wait
// in a queue behind a mutex. Longer data (a schedule, the settings of a monitor) lives in the message's own arena, which the
// receiver takes over or releases. So the two threads never share memory that could change under them.
//
// Every command gets a number, and an event carries the number of the last command the worker had seen. While a slider is being
// dragged the app ignores answers older than its latest change: the slider would jump back otherwise.
#pragma once
#include "app.h"

// ---------------------------------------------------------------- commands

typedef enum {
    CMD_SHUTDOWN,
    CMD_SETTINGS,             // data: Settings
    // Monitors.
    CMD_DISCOVER,
    CMD_CHECK_DISPLAYS,
    CMD_LOAD,
    CMD_SET_ACTIVE,
    CMD_WRITE,                // key, input, force; keep: becomes the baseline
    CMD_STEP_BRIGHTNESS,      // number
    CMD_HOTKEY,               // number: HotkeyAction; on: the monitor under the mouse
    CMD_OSD_KEY,              // number
    CMD_COMPARE,              // on
    CMD_KEEP_ALL,
    CMD_REVERT_ALL,
    CMD_REVERT_AND_QUIT,
    CMD_REPORT,
    CMD_FIRMWARE_CHECK,
    CMD_FIRMWARE_DOWNLOAD,    // text: address, path: folder
    // Profiles. `text` is the name.
    CMD_PROFILE_SAVE,
    CMD_PROFILE_APPLY,        // keep
    CMD_PROFILE_DELETE,
    CMD_PROFILE_RESTORE,      // data: Profile
    CMD_PROFILE_EXPORT,       // path; on: DisplayWidget Center format
    CMD_PROFILE_IMPORT,       // path
    // Automation.
    CMD_APPSYNC,              // data: AppSync
    CMD_SCHEDULE,             // data: Schedule
    CMD_ZENSCREEN,            // data: ZenConfig
    CMD_INSTALLED_APPS,
    // Light bar.
    CMD_BAR_REFRESH,
    CMD_BAR_POWER,            // on
    CMD_BAR_BRIGHTNESS,       // number
    CMD_BAR_FRONT,            // zones: front_on, brightness, kelvin
    CMD_BAR_RGB,              // zones: rgb_on, effect, r, g, b
    CMD_BAR_PRESET_APPLY,     // text: name
    CMD_BAR_PRESET_SAVE,
    CMD_BAR_PRESET_RESET,
    CMD_BAR_AUTOMATION,       // data: LightbarConfig
    // ProArt and the operating system.
    CMD_COLOR_REPORT,
    CMD_ICC_REFRESH,
    CMD_ICC_INSTALL,          // path
    CMD_CALIBRATION,
    CMD_DIAL_REFRESH,
    CMD_DIAL_MODE,            // number: DialMode
    CMD_DIAL_VIBRATION,       // on
    CMD_OS_REFRESH,
    CMD_OS_HDR,               // on
    CMD_OS_ROTATE,            // number: degrees
    CMD_OS_TASKBAR,           // on
    CMD_OS_THEMES,            // on: light system; keep: light apps
    // Updates and the command-line tool.
    CMD_UPDATE_CHECK,         // on: asked for by hand
    CMD_UPDATE_APPLY,         // data: UpdateInfo
    CMD_CLI,                  // call
} CommandKind;

typedef struct DaemonCall DaemonCall;

typedef struct {
    CommandKind kind;
    u32 seq;
    size_t monitor;
    char key[32], input[64];
    int number;
    bool on, force, keep;
    LightbarZones zones;
    DaemonCall *call;
    Arena arena;              // owns what the pointers below point to
    const char *text, *path;
    void *data;
} Command;

// Queues the command and wakes the worker. Takes over the arena. Returns the command's number, 0 after shutdown.
// A slider move replaces the one that is still waiting, unless something in between depends on the order.
u32 commands_push(Command c);
void commands_wait(u32 timeout_ms);                           // until there is one, or the time is up
bool commands_pop(Command *out);
bool commands_peek(Command *out);                             // a look at the next one; its pointers are not for use
bool commands_pop_if(u32 seq, Command *out);                  // only if the next one still has this number
bool commands_interrupt(size_t monitor);                      // something waits that makes further reading of this monitor useless
bool commands_have_write(size_t monitor, const char *key);
void commands_open(void);
void commands_close(void);                                    // drops what is left, and everything pushed later
void command_release(Command *c);

// ---------------------------------------------------------------- events

typedef enum {
    WE_MONITORS,              // data, count: MonitorInfo; text: hint or NULL
    WE_LOADED,                // data, count: FeatureState; on: take them as the baseline
    WE_FAILED,                // text: hint or NULL
    WE_FEATURES,              // data, count: FeatureState; on: the picture mode has settled
    WE_WRITE_DONE,            // key
    WE_BASELINE,              // data, count: FeatureState to take as the new baseline
    WE_BASELINE_FEATURE,      // the same for one setting
    WE_COMPARING,             // on
    WE_IDLE_DIM,              // on
    WE_LIGHTBAR,              // data: LightbarView, or NULL when there is none
    WE_PROFILES,              // data: Profiles
    WE_APPSYNC,               // data: AppSync; text: rule in effect or NULL
    WE_INSTALLED_APPS,        // data, count: InstalledApp
    WE_SCHEDULE,              // data: Schedule; text: entry in effect or NULL
    WE_ZENSCREEN,             // data: ZenConfig
    WE_FIRMWARE,              // data: FirmwareCheck
    WE_COLOR_REPORT,          // data: ColorReport
    WE_ICC,                   // data, count: const char *
    WE_DIAL,                  // data: DialInfo or NULL
    WE_OS,                    // data: OsInfo
    WE_REPORT,                // text
    WE_READY_TO_QUIT,
    WE_UPDATE_INFO,           // data: UpdateInfo; on: asked for by hand
    WE_UPDATE_CHECK_FAILED,
    WE_UPDATE_PROGRESS,       // text
    WE_UPDATE_FAILED,         // text
    WE_UPDATE_MANUAL,         // text, url
    WE_UPDATE_RESTART,        // text
    WE_MESSAGE,               // text; on: error
    WE_SHOW,                  // from a second start of the app. number: monitor or -1; text: page or NULL
    WE_OSD_KEY,               // from a gamepad. number: action
} WorkerEventKind;

typedef struct {
    const char *id, *model, *connector, *serial;
    ProductLine line;
    bool is_oled, is_dock, is_self_calibrating;
} MonitorInfo;
typedef struct { OsDisplay *displays; size_t count; OsThemes themes; bool has_taskbar, taskbar_autohide; } OsInfo;

typedef struct {
    WorkerEventKind kind;
    u32 seq;
    size_t monitor;
    char key[32];
    int number;
    bool on;
    Arena arena;              // owns what the pointers below point to
    const char *text, *url;
    void *data;
    size_t count;
} WorkerEvent;

void events_push(WorkerEvent e);                              // from any thread; takes over the arena and wakes the main loop
bool events_pop(WorkerEvent *out);
void events_open(void);
void events_close(void);

// Deep copies, for messages and undo.
AppSync appsync_copy(Arena *a, const AppSync *c);
Schedule schedule_copy(Arena *a, const Schedule *s);
Profile profile_copy(Arena *a, const Profile *p);
LightbarConfig lightbar_config_copy(Arena *a, const LightbarConfig *c);
LightbarPresets lightbar_presets_copy(Arena *a, const LightbarPresets *p);
LightbarState lightbar_state_copy(Arena *a, const LightbarState *s);
UpdateInfo update_copy(Arena *a, const UpdateInfo *u);
ColorReport color_report_copy(Arena *a, const ColorReport *r);

// ---------------------------------------------------------------- the thread

void worker_start(const Settings *s, bool all_vcp);
// Lets it finish what is queued, put back the brightness and end. False if it is still busy after the timeout: then the
// program has to end without it.
bool worker_stop(u32 timeout_ms);

// ---------------------------------------------------------------- inside the worker

// What is remembered about a monitor when the list of monitors is made anew.
typedef struct MonitorNote MonitorNote;
struct MonitorNote {
    MonitorNote *next;
    const char *id;
    bool retried;             // stopped answering once already
    int degrees;              // last orientation seen; -1 = none
    bool dimmed;
    u16 undimmed_brightness;
    ZenState zen;
};

typedef struct {
    Monitor *m;
    MonitorNote *note;
    bool loaded, has_base, has_live;
    VcpSet base;              // what "Revert" goes back to
    VcpSet live;              // the edited settings while the saved ones are shown
} WorkMonitor;

// Which rule was applied to which monitors, so that nothing is written twice.
typedef struct { bool valid, any_rule; char id[80]; u64 targets; } Applied;

typedef enum {
    TIMER_APPSYNC, TIMER_SCHEDULE, TIMER_IDLE, TIMER_DISPLAYS, TIMER_ROTATE, TIMER_BAR, TIMER_PERIPHERALS, TIMER_UPDATE, TIMER_COUNT
} WorkerTimer;

typedef struct {
    Settings settings;
    bool all_vcp;
    u32 seq;                  // of the command being worked on
    u64 due[TIMER_COUNT];
    Arena arena;              // notes; lives as long as the worker

    Arena monitors_arena;     // the list and everything in it
    Monitor *found;
    WorkMonitor *monitors;
    size_t monitor_count, active;
    MonitorNote *notes;
    u16 last_pip_mode;
    int osd_open_on;          // monitor whose menu the shortcut opened; -1 = none
    bool idle_dimmed;

    Arena os_arena;
    OsDisplay *displays;
    size_t display_count;

    Arena appsync_arena, schedule_arena;
    AppSync appsync;
    Schedule schedule;
    Applied appsync_applied, schedule_applied;
    ZenConfig zen;
    bool zen_changed;

    Hid bars[LIGHTBAR_MAX];
    size_t bar_count;
    Arena bar_arena, bar_auto_arena;
    LightbarState bar;
    LightbarPresets presets;
    LightbarConfig bar_auto;
    char bar_last_auto[96];   // preset the automation chose last
    bool bar_screen_off;

    Hid dial;
    bool has_dial;
} Worker;

void worker_init(Worker *w, const Settings *s, bool all_vcp);
void worker_free(Worker *w);
void worker_handle(Worker *w, Command *c);                    // does not release it
void worker_emit(Worker *w, WorkerEvent e);                   // events_push with the number of the current command
void worker_message(Worker *w, bool is_error, const char *fmt, ...) PRINTF(3, 4);

// worker_monitor.c, worker_write.c, worker_baseline.c
// Pointers to a monitor or its features are good until the monitors are looked for again. Any write that fails may do that.
Monitor *worker_monitor(Worker *w, size_t index);             // NULL when there is no such monitor
void worker_use_monitors(Worker *w, Arena *arena, Monitor *found, size_t count);  // replaces the list; takes over the arena
void worker_discover(Worker *w, bool fresh);
void worker_check_displays(Worker *w);
void worker_load(Worker *w, size_t index);
bool worker_load_next(Worker *w);                             // reads one monitor that was not read yet
bool worker_read_state(Worker *w, size_t index, const char *key, FeatureState *out);  // false when missing or unreadable
bool worker_reload_feature(Worker *w, size_t index, const char *key);
void worker_write(Worker *w, size_t index, const char *key, const char *input, bool force, bool interruptible);
bool worker_write_and_keep(Worker *w, size_t index, const char *key, const char *input, bool force);
void worker_after_cli_write(Worker *w, size_t index, const char *key, const char *input);  // re-reads what changed, and keeps it
void worker_keep_all(Worker *w, size_t index, bool tell);
void worker_apply_profile(Worker *w, size_t index, const char *name, bool keep);
bool worker_write_batch(Worker *w, const Command *first);     // writes waiting toggles together with this one; false if it is alone
bool worker_osd_key(Worker *w, size_t index, u16 op);
void worker_monitor_command(Worker *w, Command *c);

// worker_hotkeys.c
void worker_hotkey(Worker *w, HotkeyAction action, bool under_mouse);

// worker_automation.c
bool worker_timer_needed(const Worker *w, WorkerTimer t);     // whether there is anything to look at
bool worker_bar_needs_apps(const Worker *w);
void worker_poll_appsync(Worker *w, const RunningApps *apps);
void worker_poll_schedule(Worker *w);
void worker_poll_idle(Worker *w);
void worker_undim(Worker *w);
void worker_poll_rotation(Worker *w);
void worker_poll_lightbar(Worker *w, const RunningApps *apps);  // apps: only used when worker_bar_needs_apps()
void worker_poll_zenscreen(Worker *w);
void worker_emit_automation(Worker *w);                       // the three configurations, once at the start
void worker_automation_command(Worker *w, Command *c);

// worker_devices.c
void worker_refresh_lightbar(Worker *w);
void worker_apply_bar_zones(Worker *w);
void worker_apply_bar_preset(Worker *w, const char *name);
void worker_emit_lightbar(Worker *w, const char *active_preset);
void worker_refresh_dial(Worker *w);
void worker_poll_dial(Worker *w);
void worker_reconnect(Worker *w);
void worker_emit_os(Worker *w);
void worker_emit_icc(Worker *w);
void worker_device_command(Worker *w, Command *c);
void worker_check_update(Worker *w, bool by_hand);

// ---------------------------------------------------------------- the local server (daemon.c, worker_cli.c)

typedef enum { CLI_LIST, CLI_STATUS, CLI_GET, CLI_SET, CLI_APPLY_PROFILE } CliKind;
typedef struct { CliKind kind; const char *display, *feature, *value, *name; bool all, force; } CliRequest;  // display may be NULL
bool cli_request_parse(const Json *j, CliRequest *out, Err *err);
Json *worker_cli(Worker *w, Arena *a, const CliRequest *r);
Json *cli_error(Arena *a, const char *text);

const CliRequest *daemon_call_request(const DaemonCall *c);
Arena *daemon_call_arena(DaemonCall *c);
void daemon_call_answer(DaemonCall *c, const Json *reply);    // NULL: no answer. Call it once for every CMD_CLI

bool daemon_activate_existing(int monitor, const char *page, bool show);  // true when the app is running already
void daemon_start(void);
void daemon_stop(void);

// ---------------------------------------------------------------- helpers with one version per system

bool autostart_enabled(void);
bool autostart_set(bool on, Err *err);
bool idle_time_ms(u64 *out);                                  // since the last key press or mouse move; false if unknown
void idle_end(void);                                          // closes what idle_time_ms() keeps open. Both: worker thread only

void gamepad_enable(bool on);                                 // off also waits for its thread to end

void overlay_identify(const OsDisplay *displays, size_t count);
void overlay_target_mode(const ScreenRect *area);             // darkens it, except for the window in use; NULL ends it

// shortcuts.c
void shortcuts_apply(const Hotkeys *h);                       // registers them, or none when they are turned off
void shortcuts_stop(void);
typedef struct { enum { SHORTCUT_NONE, SHORTCUT_ACTION, SHORTCUT_OSD_KEY } kind; HotkeyAction action; u16 op; } Shortcut;
Shortcut shortcut_pressed(const Hotkeys *h, int id);          // what to do for EV_HOTKEY
bool shortcut_key(const KeyCombo *c, u8 *mods, int *key);     // false if it cannot be registered
