// The settings that Revert goes back to and Compare shows, profiles, and the commands for one
// monitor.
#include "base/error.h"
#include "base/text.h"
#include "monitor/firmware_version.h"
#include "remote/report.h"
#include "worker_parts.h"
#include <stdio.h>

// ---- the baseline that Revert goes back to

void worker_keep_all(Worker *w, size_t index, bool tell) {
    Monitor *m = worker_monitor(w, index);
    if (!m) return;
    WorkMonitor *work = &w->monitors[index];
    WorkerEvent e = monitor_event(WE_BASELINE, index), compare = monitor_event(WE_COMPARING, index);
    FeatureState *list = e.data = NEW_ARRAY(&e.arena, FeatureState, MAX_FEATURES);
    ReadCache cache = {.arena = &e.arena};
    monitor_undo_snapshot(m, &cache, &work->base);
    work->has_base = true;
    work->has_live = false;
    FeatureList defs;
    size_t def_count = monitor_features(m, false, defs);
    bool os_hdr = os_sends_hdr(w, m);
    for (size_t i = 0; i < def_count; i++) {
        if (!monitor_is_undoable(m, defs[i])) continue;
        read_state(m, defs[i], &cache, os_hdr, NULL, &list[e.count]);
        if (list[e.count].undoable) e.count++;
    }
    worker_emit(w, e);
    worker_emit(w, compare);
    if (tell) worker_message(w, false, "Kept current settings as baseline");
}

static void put_in_base(VcpSet *base, const FeatureState *s, Vcp vcp) {
    const Feature *f = &s->def;
    u16 before = set_has(base, f->code) ? base->value[f->code] : vcp.current, after = vcp.current;
    if (f->code == VCP_TOGGLES)
        after = (s->on ? before | f->bit : before & ~f->bit) & ~PIXEL_CLEANING_BIT;
    else if (f->packed)
        after = (before & ~f->mask) | (vcp.current & f->mask);
    set_put(base, f->code, after);
}

static void keep_one(Worker *w, size_t index, const char *key) {
    Monitor *m = worker_monitor(w, index);
    const Feature *f = m ? monitor_feature(m, key) : NULL;
    WorkerEvent e = monitor_event(WE_BASELINE_FEATURE, index);
    if (!f || monitor_unsupported(m, f, &e.arena) || !monitor_is_undoable(m, f)) {
        arena_release(&e.arena);
        return;
    }
    ReadCache cache = {.arena = &e.arena};
    FeatureState *s = e.data = NEW(&e.arena, FeatureState);
    e.count = 1;
    read_state(m, f, &cache, os_sends_hdr(w, m), NULL, s);
    Vcp vcp;
    if (!s->supported || !s->undoable || !monitor_get_cached(m, f->code, &cache, &vcp, NULL)) {
        arena_release(&e.arena);
        return;
    }
    put_in_base(&w->monitors[index].base, s, vcp);
    worker_emit(w, e);
}

void worker_keep_written(Worker *w, size_t index, const char *key) {
    if (is_any(key, "mode", "color-space", "reset", NULL)) {
        worker_keep_all(w, index, false);
        return;
    }
    const Link *link = link_of(key);
    if (!link) keep_one(w, index, key);
    for (size_t i = 0; link && i < COUNT(link->changed) && link->changed[i]; i++)
        keep_one(w, index, link->changed[i]);
}

static void emit_comparing(Worker *w, size_t index, bool on) {
    WorkerEvent e = monitor_event(WE_COMPARING, index);
    e.on = on;
    worker_emit(w, e);
}

// Shows the saved settings while `on`, and puts the edited ones back afterwards.
static void worker_compare(Worker *w, size_t index, bool on) {
    Monitor *m = worker_monitor(w, index);
    if (!m || w->monitors[index].has_live == on) return;
    WorkMonitor *work = &w->monitors[index];
    if (on) monitor_undo_snapshot(m, NULL, &work->live);
    work->has_live = on;
    const VcpSet *wanted = on ? &work->base : &work->live;
    if (!on || work->has_base) {
        monitor_apply(m, wanted, true, NULL);
        worker_load(w, index);
    }
    emit_comparing(w, index, on);
}

static void worker_revert_all(Worker *w, size_t index) {
    Monitor *m = worker_monitor(w, index);
    if (!m || !w->monitors[index].has_base) return;
    w->monitors[index].has_live = false;
    Err err;
    if (monitor_apply(m, &w->monitors[index].base, true, &err) < 0)
        worker_message(w, true, "Couldn't revert settings: %s", err.msg);
    else
        worker_message(w, false, "Reverted monitor settings");
    worker_load(w, index);
    emit_comparing(w, index, false);
}

static void worker_revert_and_quit(Worker *w) {
    worker_undim(w);
    for (size_t i = 0; i < w->monitor_count; i++) {
        if (w->monitors[i].has_base)
            monitor_apply(w->monitors[i].m, &w->monitors[i].base, true, NULL);
    }
    worker_emit(w, (WorkerEvent){.kind = WE_READY_TO_QUIT});
}

// ---- profiles, menu keys, firmware

void worker_apply_profile(Worker *w, size_t index, const char *name, bool keep) {
    Monitor *m = worker_monitor(w, index);
    if (!m) return;
    Arena t = {0};
    Profile p;
    Err err;
    bool ok = profile_load(&t, name, &p, &err) && profile_apply(m, &p, &err) >= 0;
    arena_release(&t);
    if (!ok) {
        worker_message(w, true, "Couldn't apply profile \"%s\": %s", name, err.msg);
        return;
    }
    worker_message(w, false, "Applied profile \"%s\"", name);
    worker_load(w, index);
    if (keep) worker_keep_all(w, index, false);
}

// Only where 0xEB is the remote of the on-screen menu: on old monitors it is the power key lock.
bool worker_osd_key(Worker *w, size_t index, u16 op) {
    Monitor *m = worker_monitor(w, index);
    if (!m) return false;
    Err err;
    bool ok = monitor_feature(m, "osd") ? monitor_set(m, VCP_OSD_OPERATE, op, &err)
                                        : fail(&err, "this monitor has no on-screen menu remote");
    if (!ok) worker_message(w, true, "OSD command failed: %s", err.msg);
    return ok;
}

static void check_firmware(Worker *w, size_t index) {
    Monitor *m = worker_monitor(w, index);
    if (!m) return;
    Firmware installed;
    Err err;
    if (!monitor_firmware_versions(m, &installed.version, &installed.mcu, &err)) {
        worker_message(w, true, "Firmware check failed: %s", err.msg);
        return;
    }
    WorkerEvent e = monitor_event(WE_FIRMWARE, index);
    FirmwareCheck *check = e.data = NEW(&e.arena, FirmwareCheck);
    *check = firmware_check(&e.arena, str_dup(&e.arena, m->model), installed);
    if (check->up_to_date)
        worker_message(w, false, "%s firmware is up to date", check->model);
    else
        worker_message(w, false, "Firmware update available for %s", check->model);
    worker_emit(w, e);
}

static void download_firmware(Worker *w, const Command *c) {
    Arena t = {0};
    Err err;
    const char *path = firmware_download(&t, c->text, c->path, &err);
    if (path)
        worker_message(w, false, "Downloaded firmware to %s", path);
    else
        worker_message(w, true, "Firmware download failed: %s", err.msg);
    arena_release(&t);
}

static void make_report(Worker *w, size_t index) {
    Monitor *m = worker_monitor(w, index);
    if (!m) return;
    WorkerEvent e = monitor_event(WE_REPORT, index);
    e.text = device_report(&e.arena, m);
    worker_emit(w, e);
}

void worker_monitor_command(Worker *w, Command *c) {
    size_t i = c->monitor;
    char step[16];
    switch (c->kind) {
    case CMD_DISCOVER:
        for (MonitorNote *n = w->notes; n; n = n->next)
            n->retried = false;
        worker_discover(w, true);
        break;
    case CMD_CHECK_DISPLAYS: worker_check_displays(w); break;
    case CMD_LOAD:
        if (i < w->monitor_count && !w->monitors[i].loaded) worker_load(w, i);
        break;
    case CMD_SET_ACTIVE: w->active = i; break;
    case CMD_WRITE:
        if (c->keep)
            worker_write_and_keep(w, i, c->key, c->input, c->force);
        else if (!worker_write_batch(w, c))
            worker_write(w, i, c->key, c->input, c->force, true);
        break;
    case CMD_STEP_BRIGHTNESS:
        snprintf(step, sizeof step, "%+d", c->number);
        worker_write_and_keep(w, i, "brightness", step, false);
        break;
    case CMD_HOTKEY: worker_hotkey(w, (HotkeyAction)c->number, c->on); break;
    case CMD_OSD_KEY: worker_osd_key(w, i, (u16)c->number); break;
    case CMD_COMPARE: worker_compare(w, i, c->on); break;
    case CMD_KEEP_ALL: worker_keep_all(w, i, true); break;
    case CMD_REVERT_ALL: worker_revert_all(w, i); break;
    case CMD_REVERT_AND_QUIT: worker_revert_and_quit(w); break;
    case CMD_REPORT: make_report(w, i); break;
    case CMD_FIRMWARE_CHECK: check_firmware(w, i); break;
    case CMD_FIRMWARE_DOWNLOAD: download_firmware(w, c); break;
    default: break;
    }
}
