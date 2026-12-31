// See downloads.h.
//
// Jobs of the same kind wait for each other: two downloads into the same file, or two answers to
// the same question, would get in each other's way. A thread ends when its line is empty. Nobody
// waits for one at the end of the program, so a job has all its memory with it, and its events go
// nowhere once the channel is closed.
#include "downloads.h"
#include "base/text.h"
#include "base/thread.h"

typedef enum {
    CHECK_FIRMWARE,
    DOWNLOAD_FIRMWARE,
    COLOR_REPORT,
    CHECK_UPDATE,
    INSTALL_UPDATE,
    JOB_KINDS,
} JobKind;

typedef struct Job Job;
struct Job {
    JobKind kind;
    MonitorHandle monitor;
    // The job itself lives in it too.
    Arena arena;
    Job *next;
    union {
        struct {
            const char *model;
            Firmware installed;
        } check_firmware;
        struct {
            const char *url, *folder;
        } download_firmware;
        struct {
            const char *serial;
        } color_report;
        struct {
            bool by_hand;
        } check_update;
        UpdateInfo update;
    };
};

// One for the program, because the threads may outlive the service.
static struct {
    Mutex lock;
    // By kind. The first of each line is the one being done.
    Job *line[JOB_KINDS];
} jobs = {.lock = MUTEX_INIT};

// ---- the jobs, on their threads

static bool check_firmware(Job *job, Err *err) {
    Event e = {.kind = EVENT_FIRMWARE, .monitor = job->monitor};
    const char *model = str_dup(&e.arena, job->check_firmware.model);
    if (!firmware_check(&e.arena, model, job->check_firmware.installed, &e.firmware, err)) {
        arena_release(&e.arena);
        return false;
    }
    if (e.firmware.up_to_date)
        event_message(false, "%s firmware is up to date", model);
    else
        event_message(false, "Firmware update available for %s", model);
    event_send(e);
    return true;
}

static bool download_firmware(Job *job, Err *err) {
    const char *path = firmware_download(&job->arena, job->download_firmware.url,
                                         job->download_firmware.folder, err);
    if (path) event_message(false, "Downloaded firmware to %s", path);
    return path;
}

static bool fetch_color_report(Job *job, Err *err) {
    Event e = {.kind = EVENT_COLOR_REPORT, .monitor = job->monitor};
    e.color_report = NEW(&e.arena, ColorReport);
    if (!color_report_fetch(&e.arena, job->color_report.serial, e.color_report, err)) {
        arena_release(&e.arena);
        return false;
    }
    event_message(false, "Loaded factory report for %s", e.color_report->model);
    event_send(e);
    return true;
}

static bool check_update(Job *job, Err *err) {
    Event e = {.kind = EVENT_UPDATE, .update.by_hand = job->check_update.by_hand};
    if (!update_check(&e.arena, &e.update.info, err)) {
        arena_release(&e.arena);
        return false;
    }
    event_send(e);
    return true;
}

static bool install_update(Job *job, Err *err) {
    UpdateOutcome outcome;
    if (!update_apply(&job->arena, &job->update, true, false, &outcome, err)) return false;
    Event e = {.kind = EVENT_UPDATE_DONE, .update_done.restarting = outcome.restarting};
    e.update_done.message = str_dup(&e.arena, outcome.message);
    e.update_done.url = str_dup(&e.arena, outcome.url);
    event_send(e);
    return true;
}

static void send_text(EventKind kind, const char *text) {
    Event e = {.kind = kind};
    e.text = str_dup(&e.arena, text);
    event_send(e);
}

static void report_failure(const Job *job, const char *reason) {
    switch (job->kind) {
    case CHECK_FIRMWARE: event_message(true, "Firmware check failed: %s", reason); break;
    case DOWNLOAD_FIRMWARE: event_message(true, "Firmware download failed: %s", reason); break;
    case COLOR_REPORT: event_message(true, "Color report unavailable: %s", reason); break;
    case CHECK_UPDATE:
        // Nobody waits for one that the program does by itself.
        if (job->check_update.by_hand) send_text(EVENT_UPDATE_CHECK_FAILED, reason);
        break;
    case INSTALL_UPDATE: send_text(EVENT_UPDATE_FAILED, reason); break;
    case JOB_KINDS: break;
    }
}

static void carry_out(Job *job) {
    Err err;
    bool ok = true;
    switch (job->kind) {
    case CHECK_FIRMWARE: ok = check_firmware(job, &err); break;
    case DOWNLOAD_FIRMWARE: ok = download_firmware(job, &err); break;
    case COLOR_REPORT: ok = fetch_color_report(job, &err); break;
    case CHECK_UPDATE: ok = check_update(job, &err); break;
    case INSTALL_UPDATE: ok = install_update(job, &err); break;
    case JOB_KINDS: break;
    }
    if (!ok) report_failure(job, err.msg);
}

// ---- the lines

// Takes the first job of its line away and returns the one behind it.
static Job *finish(Job *job) {
    mutex_lock(&jobs.lock);
    Job *next = job->next;
    jobs.line[job->kind] = next;
    mutex_unlock(&jobs.lock);
    Arena arena = job->arena;
    arena_release(&arena);
    return next;
}

static void work_through_line(void *first) {
    for (Job *job = first; job; job = finish(job))
        carry_out(job);
}

// Takes the arena over.
static void start(Job job) {
    Job *own = NEW(&job.arena, Job);
    *own = job;
    mutex_lock(&jobs.lock);
    Job **end = &jobs.line[own->kind];
    bool must_wait = *end;
    while (*end)
        end = &(*end)->next;
    *end = own;
    mutex_unlock(&jobs.lock);
    if (must_wait) return;
    Thread thread;
    if (thread_start(&thread, work_through_line, own)) {
        thread_detach(thread);
        return;
    }
    report_failure(own, "couldn't start a thread");
    finish(own);
}

// ---- requests

static void start_firmware_check(const Desk *d, MonitorHandle handle) {
    Monitor *m = desk_monitor(d, handle);
    if (!m) return;
    Job job = {.kind = CHECK_FIRMWARE, .monitor = handle};
    Err err;
    if (!monitor_firmware(m, &job.check_firmware.installed, &err)) {
        event_message(true, "Firmware check failed: %s", err.msg);
        return;
    }
    job.check_firmware.model = str_dup(&job.arena, m->model.name);
    start(job);
}

static void start_firmware_download(const Request *r) {
    Job job = {.kind = DOWNLOAD_FIRMWARE};
    job.download_firmware.url = str_dup(&job.arena, r->download_firmware.url);
    job.download_firmware.folder = str_dup(&job.arena, r->download_firmware.folder);
    start(job);
}

static void start_color_report(const Desk *d, MonitorHandle handle) {
    const Monitor *m = desk_monitor(d, handle);
    if (!m) return;
    if (!m->edid.has_serial) {
        event_message(true, "Monitor serial number missing from EDID");
        return;
    }
    Job job = {.kind = COLOR_REPORT, .monitor = handle};
    job.color_report.serial = str_dup(&job.arena, m->edid.serial);
    start(job);
}

static void start_update(const UpdateInfo *update) {
    Event e = {.kind = EVENT_UPDATE_PROGRESS};
    e.text = str_fmt(&e.arena, "Downloading %s…", update->tag);
    event_send(e);
    Job job = {.kind = INSTALL_UPDATE};
    job.update = update_copy(&job.arena, update);
    start(job);
}

void downloads_check_update(bool by_hand) {
    start((Job){.kind = CHECK_UPDATE, .check_update.by_hand = by_hand});
}

bool downloads_request(Desk *d, const Request *r) {
    switch (r->kind) {
    case REQUEST_CHECK_FIRMWARE: start_firmware_check(d, r->monitor); return true;
    case REQUEST_DOWNLOAD_FIRMWARE: start_firmware_download(r); return true;
    case REQUEST_COLOR_REPORT: start_color_report(d, r->monitor); return true;
    case REQUEST_INSTALL_UPDATE: start_update(&r->install_update); return true;
    default: return false;
    }
}
