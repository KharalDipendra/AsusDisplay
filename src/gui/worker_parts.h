// Shared by worker_monitor.c, worker_write.c and worker_baseline.c.
#pragma once
#include "worker.h"

typedef const Feature *FeatureList[MAX_FEATURES];

static inline WorkerEvent monitor_event(WorkerEventKind kind, size_t index) { return (WorkerEvent){.kind = kind, .monitor = index}; }

bool is_any(const char *s, ...) __attribute__((sentinel));    // is_any(key, "red", "green", "blue", NULL)
bool in_list(const char *s, const char *const *list, size_t count);  // the list may end early with NULL

bool os_sends_hdr(const Worker *w, const Monitor *m);         // the system has HDR switched on for this monitor
typedef struct { char text[96]; } ModeName;                   // empty when it cannot be read
ModeName mode_name(Monitor *m, ReadCache *cache);
// Reads one setting and works out why it is locked, if it is. `mode` names the picture mode for that reason; NULL if unknown.
void read_state(Monitor *m, const Feature *f, ReadCache *cache, bool os_hdr, const char *mode, FeatureState *out);

// A monitor stopped answering: looks for monitors again the first time, and reports it as lost the second time.
void worker_recover(Worker *w, size_t index);

// The settings that change together with `key` in every monitor, itself included. NULL when there are none.
typedef struct { const char *written[3], *changed[8]; } Link;
const Link *link_of(const char *key);

void worker_compare(Worker *w, size_t index, bool on);
void worker_revert_all(Worker *w, size_t index);
void worker_revert_and_quit(Worker *w);
void worker_keep_written(Worker *w, size_t index, const char *key);  // this setting, and what changed with it
