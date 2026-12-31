// The monitors as they are on screen: a copy of what the service last told, and on top of it what a
// person has just changed (monitors_edit.h). What can be read off it is in monitor_rows.h.
#pragma once
#include "base/arena.h"
#include "service/channel.h"

// One setting. There is one for every SettingId, so it is found by number; `state.setting` is NULL
// when the monitor has no such setting.
typedef struct {
    SettingState state;
    // The request that will change it, and when it was sent. Answers from before are old. 0 when
    // none is on its way.
    u32 request;
    u64 sent_at;
} Row;
// Then "Syncing…" is shown beside it.
enum { SYNCING_AFTER_MS = 120 };

typedef struct {
    MonitorInfo info;
    // Until its settings were read there is nothing to show.
    bool is_read;
    bool is_lost;
    // Another picture mode was chosen, and what belongs to it is still being read.
    bool is_changing_mode;
    // The saved values are shown, not the edited ones.
    bool is_comparing;
    Row rows[SETTING_COUNT];
    // NULL until asked for.
    const FirmwareCheck *firmware;
    const ColorReport *report;
    // The bar with "Keep" and "Revert all" stays a moment after the last change is gone.
    u64 footer_until;
    bool had_changes;
    // The person was done with the changes, so it does not stay.
    bool is_done_with_changes;
    Arena info_arena, firmware_arena, report_arena;
} MonitorView;

typedef struct {
    // By handle. Those that are gone are not `present`.
    MonitorView **at;
    size_t handle_count;
    // The handles of those that are there, in the order of the tabs.
    MonitorHandle *present;
    size_t count;
    // The handle of the one that is shown, or that will be once it is found: see monitors_active().
    MonitorHandle active;
    bool is_searching;
    // What to try when none was found or one stopped answering. Empty when there is nothing to say.
    char hint[512];
    // Brightness is down because nobody is there. It does not count as changed.
    bool is_idle_dimmed;
    // When a change on its way has taken long enough to say so.
    u64 badge_at;
    Arena arena;
} MonitorsView;

// NULL when it is not there.
const MonitorView *monitors_get(const MonitorsView *v, MonitorHandle monitor);
const MonitorView *monitors_active(const MonitorsView *v);

// Every event about monitors but the report for support, which is no more than a text.
void monitors_take(MonitorsView *v, Event *e);
// Ends what is only shown for a moment. True when that changed something.
bool monitors_tick(MonitorsView *v, u64 now);
// UINT64_MAX when there is nothing to wait for.
u64 monitors_next_tick(const MonitorsView *v);
void monitors_release(MonitorsView *v);

// Makes it the active one. Does nothing when it is not there.
void monitors_show(MonitorsView *v, MonitorHandle monitor);
void monitors_find_again(MonitorsView *v);
// For what needs no more than the name of the active monitor: a report, its firmware, calibrating.
void monitors_ask(const MonitorsView *v, RequestKind kind);
