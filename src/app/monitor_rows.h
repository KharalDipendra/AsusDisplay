// What a page wants to know about the monitors and their settings: which there are, what can be
// chosen, why one can't be changed, what was changed and not kept, and what to call things. Nothing
// here changes a view.
#pragma once
#include "monitors_view.h"

// NULL when the monitor does not have it. `m` may be NULL.
const Row *monitor_row(const MonitorView *m, SettingId id);
// The active monitor's.
const Row *monitors_row(const MonitorsView *v, SettingId id);

// Why it can't be changed, as a sentence, or NULL when it can. `gets_hdr`: the system sends HDR.
const char *row_lock_text(const MonitorView *m, const Row *r, bool gets_hdr, char out[160]);
// There is one, and nothing stops it from being changed. `r` may be NULL.
bool row_is_usable(const Row *r);
// It was sent, and the monitor takes its time.
bool row_is_syncing(const Row *r);
bool row_is_changed(const MonitorsView *v, const MonitorView *m, const Row *r);

// ---- choices

// The first choice of the HDR mode. It is what the monitor reports without an HDR signal, and it
// cannot be chosen.
enum { NO_HDR_SIGNAL = 0 };

// As many as SettingState has bits for.
enum { CHOICES_MAX = 128 };
typedef struct {
    const Choice *at[CHOICES_MAX];
    size_t count;
} RowChoices;

// Those that can be chosen, in the order of the catalog. `r` may be NULL, which has none.
RowChoices row_choices(const Row *r);
// The one in effect. NULL when the monitor reports none that it has.
const Choice *row_chosen(const Row *r);
bool row_has_choice(const Row *r, u16 value);

// ---- the monitor as a whole

// How many settings differ from what "Revert all" goes back to.
size_t monitor_changes(const MonitorsView *v, const MonitorView *m);
bool monitor_has_footer(const MonitorsView *v, const MonitorView *m);
// "PG32UCDM (2 changes), VG27AQ (1 change)", empty when there are none.
char *monitors_changes_text(Arena *a, const MonitorsView *v);
// The model, with a number when there are two alike.
char *monitor_label(Arena *a, const MonitorsView *v, const MonitorView *m);
// "OLED · DP-1". May be empty.
char *monitor_details(Arena *a, const MonitorView *m);
