// See computer.h.
#include "computer.h"
#include "system/calibration.h"
#include "system/icc.h"

// ---- telling the app

void computer_publish(void) {
    Event e = {.kind = EVENT_COMPUTER};
    ComputerInfo *info = &e.computer;
    info->displays = os_displays(&e.arena, &info->display_count);
    info->themes = os_themes();
    info->has_taskbar = os_taskbar_autohide(&info->taskbar_hides, NULL);
    event_send(e);
}

void computer_publish_color_profiles(void) {
    Event e = {.kind = EVENT_COLOR_PROFILES};
    StrList paths = icc_list(&e.arena);
    e.color_profiles.at = paths.at;
    e.color_profiles.count = paths.len;
    event_send(e);
}

static void publish_programs(void) {
    Event e = {.kind = EVENT_PROGRAMS};
    e.programs.at = installed_apps(&e.arena, &e.programs.count);
    event_send(e);
}

static void publish_or_complain(bool ok, const Err *err) {
    if (ok)
        computer_publish();
    else
        event_message(true, "%s", err->msg);
}

// ---- the operating system

static void set_hdr(Desk *d, MonitorHandle handle, bool on) {
    enum { SETTLE_MS = 250 };
    const Monitor *m = desk_monitor(d, handle);
    Err err;
    if (!m) return;
    bool ok = os_set_hdr(m->id, on, &err);
    publish_or_complain(ok, &err);
    if (!ok || !d->seats[handle].is_read) return;
    // The picture goes away for a moment, and the monitor has other settings in HDR.
    monitor_pause(m, SETTLE_MS);
    desk_read(d, handle);
}

static void rotate(Desk *d, MonitorHandle handle, u16 degrees) {
    const Monitor *m = desk_monitor(d, handle);
    Err err;
    if (m) publish_or_complain(os_rotate(m->id, m->connector, degrees, &err), &err);
}

static void set_theme(OsThemes themes) {
    Err err;
    bool ok = os_set_system_theme(themes.system_light, &err)
              && os_set_app_theme(themes.app_light, &err);
    publish_or_complain(ok, &err);
}

static void set_taskbar(bool hides) {
    Err err;
    publish_or_complain(os_set_taskbar_autohide(hides, &err), &err);
}

// ---- colour

static void install_color_profile(const char *path) {
    Arena t = {0};
    Err err;
    const char *installed = icc_install(&t, path, &err);
    if (installed) {
        computer_publish_color_profiles();
        event_message(false, "Installed ICC profile %s", installed);
    } else {
        event_message(true, "ICC install failed: %s", err.msg);
    }
    arena_release(&t);
}

static void calibrate(const Desk *d, MonitorHandle handle) {
    const Monitor *m = desk_monitor(d, handle);
    if (!m) return;
    Arena t = {0};
    Err err;
    const char *serial = m->edid.has_serial ? m->edid.serial : NULL;
    const char *started = proart_calibration_launch(&t, m->model.name, serial, NULL, &err);
    event_message(!started, "%s", started ? started : err.msg);
    arena_release(&t);
}

// ---- requests

bool computer_request(Desk *d, const Request *r) {
    switch (r->kind) {
    case REQUEST_READ_COMPUTER: computer_publish(); return true;
    case REQUEST_HDR: set_hdr(d, r->monitor, r->hdr.on); return true;
    case REQUEST_ROTATE: rotate(d, r->monitor, r->rotate.degrees); return true;
    case REQUEST_TASKBAR: set_taskbar(r->taskbar.on); return true;
    case REQUEST_THEME: set_theme(r->theme); return true;
    case REQUEST_LIST_PROGRAMS: publish_programs(); return true;

    case REQUEST_LIST_COLOR_PROFILES: computer_publish_color_profiles(); return true;
    case REQUEST_INSTALL_COLOR_PROFILE:
        install_color_profile(r->install_color_profile.path);
        return true;
    case REQUEST_CALIBRATE: calibrate(d, r->monitor); return true;
    default: return false;
    }
}
