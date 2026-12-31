// Shared by the app_*.c files.
#pragma once
#include "worker.h"

// ---------------------------------------------------------------- app.c

void app_toast(App *a, bool is_error, UndoKind undo, const char *fmt, ...) PRINTF(4, 5);
// Queues a command for the worker and returns its number. The first is for the active monitor and nothing else to say.
u32 app_send(App *a, CommandKind kind);
u32 app_send_text(App *a, CommandKind kind, const char *text);

// ---------------------------------------------------------------- app_state.c

FeatureState *monitor_feature_state(AppMonitor *m, const char *key);      // NULL when it has none
const Baseline *monitor_baseline(const AppMonitor *m, const char *key);
void baseline_take(AppMonitor *m, const FeatureState *f);                 // its value now becomes the baseline, if it can have one
void feature_set_current(FeatureState *f, u16 value);                     // also in the text, when that is "current / max"
void app_wake_for_badge(App *a, u64 since);                               // when a change sent at that time starts to show "Syncing…"
void app_mark_pending(App *a, AppMonitor *m, const char *key, u32 seq);

void app_sync_pages(App *a);                                              // which pages there are, and leaves one that is gone
void app_sync_theme(App *a);
void app_sync_target_mode(App *a);
void app_sync_footer(App *a);                                             // after anything that may change a setting
void app_forget_footer(AppMonitor *m);                                    // Keep and Revert all hide it without a delay

// ---------------------------------------------------------------- app_actions.c, app_rules.c

void app_write(App *a, const char *key, const char *input, bool force, bool keep);
void app_note_ids(App *a);                                                // so that new rules get ids that were never used
