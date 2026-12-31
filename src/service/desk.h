// The monitors on the desk: finding them, finding them again, reading their settings, and telling
// the app what they are now. For the service's thread alone.
#pragma once
#include "channel.h"
#include "undo.h"

// The place of one monitor. It is kept while the monitor is gone, so a handle always means the same
// monitor.
typedef struct {
    // NULL while it is gone. Good until the monitors are looked for again, which every failed write
    // may do.
    Monitor *monitor;
    // The serial number is NULL when the monitor gives none.
    const char *id, *model, *serial;
    // All its settings were read since it was found.
    bool is_read;
    // It stopped answering, so the monitors were looked for once more.
    bool was_searched;
    // That did not help. It is left alone until the displays change.
    bool is_lost;

    // Settings that were to be read after a change, but something newer waited. What the app shows
    // for them is old until change_read_rest() has read them.
    bool is_outdated[SETTING_COUNT];
    // The picture mode among them was not reported yet, and which one it will be.
    bool awaits_mode;
    u16 mode_to_come;

    // What "Revert" goes back to. It stays while the monitor is gone.
    Undo undo;
} Seat;

typedef struct {
    const Preferences *preferences;
    bool list_missing;

    // By handle.
    Seat *seats;
    size_t seat_count, seat_room;
    // The monitors that are there, as monitors_find() gives them.
    Monitor *found;
    size_t found_count;
    // The one on screen, or NO_MONITOR.
    MonitorHandle shown;

    // What the system knew about the displays when they were last looked at.
    const OsDisplay *displays;
    size_t display_count;

    // Ends with the service, with the next search, and with the next look at the displays.
    Arena arena, found_arena, displays_arena;
} Desk;

void desk_open(Desk *d, const Preferences *preferences, bool list_missing);
void desk_close(Desk *d);

// ---- finding

// Looks for monitors and tells the app. `forget`: by hand, so nothing remembered about them counts.
void desk_find(Desk *d, bool forget);
// Looks for them again if the displays are not the ones from last time, or if one was lost. Returns
// whether the displays are others.
bool desk_check_displays(Desk *d);
// Takes the displays as they are, for a change that the program itself made.
void desk_note_displays(Desk *d);
// After a failure: looks for the monitors again, or gives this one up when that was done already.
void desk_recover(Desk *d, MonitorHandle handle);
// Asks the monitor for one value. If it was given up and answers after all, it is read again.
bool desk_answers(Desk *d, MonitorHandle handle);

// ---- which one

// NULL when there is no such monitor or it is gone.
Monitor *desk_monitor(const Desk *d, MonitorHandle handle);
MonitorHandle desk_handle(const Desk *d, const Monitor *m);
// The handles of the monitors meant by a rule: a model, "all", or NULL for the one on screen.
size_t desk_meant(const Desk *d, const char *model, Arena *a, MonitorHandle **out);
// The one the mouse is on, or the one on screen.
MonitorHandle desk_under_mouse(const Desk *d);

// ---- reading

// Reads all settings and tells the app. Once that was done, it stops when something waits that
// makes it useless, and desk_read_next() starts over.
void desk_read(Desk *d, MonitorHandle handle);
// The same, and what the monitor has becomes what "Revert" goes back to.
void desk_read_and_keep(Desk *d, MonitorHandle handle);
// Reads one monitor that was not read yet, the one on screen first. False when all were read.
bool desk_read_next(Desk *d);
// All were read, but for those that were given up.
bool desk_is_read(const Desk *d);

// Tells the app about some settings, and asks the monitor for those that may have changed since
// they were read. False when it gave no value for any.
bool desk_publish(Desk *d, MonitorHandle handle, const SettingId *ids, size_t count);

// Notes that the values which the app has are old.
void desk_note_outdated(Desk *d, MonitorHandle handle, const SettingId *ids, size_t count);
// Whether the monitor shows the saved values instead of the edited ones.
void desk_tell_comparing(const Desk *d, MonitorHandle handle);

// A change whose result becomes what "Revert" goes back to.
typedef struct {
    SettingId id;
    const Effect *effect;
} Kept;
typedef struct {
    // The change that these settings are told for. NULL when it is not kept.
    const Kept *kept;
    // See Event.
    bool is_new_mode;
    // Leave out settings that a waiting edit will change, and stop when something waits that makes
    // all of it useless.
    bool gives_way;
} PublishOptions;
typedef enum {
    PUBLISHED,
    // The monitor gave no value for any.
    PUBLISHED_NOTHING,
    // It gave way.
    PUBLISHED_NOT_WANTED,
} Published;
// When it gave way, all of them are noted as outdated.
Published desk_publish_with(Desk *d, MonitorHandle handle, const SettingId *ids, size_t count,
                            PublishOptions options);
