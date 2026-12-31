#include "computer_view.h"
#include "base/text.h"
#include "system/autostart.h"

void computer_take(ComputerView *v, Event *e) {
    if (e->kind == EVENT_COMPUTER) {
        v->info = e->computer;
        arena_move(&v->info_arena, &e->arena);
    } else {
        v->color_profiles = e->color_profiles.at;
        v->color_profile_count = e->color_profiles.count;
        arena_move(&v->color_profiles_arena, &e->arena);
    }
}

void computer_release(ComputerView *v) {
    arena_release(&v->info_arena);
    arena_release(&v->color_profiles_arena);
}

// ---- what a page wants to know

const OsDisplay *computer_display(const ComputerView *v, const MonitorInfo *monitor) {
    for (size_t i = 0; i < v->info.display_count; i++)
        if (same_display(v->info.displays[i].id, monitor->id)) return &v->info.displays[i];
    return NULL;
}

bool computer_sends_hdr(const ComputerView *v, const MonitorInfo *monitor) {
    const OsDisplay *display = computer_display(v, monitor);
    return display && display->hdr_enabled;
}

// ---- what a person does

void computer_read_again(void) {
    request_send((Request){.kind = REQUEST_READ_COMPUTER});
}

void computer_set_hdr(MonitorHandle monitor, bool on) {
    request_send((Request){.kind = REQUEST_HDR, .monitor = monitor, .hdr = {.on = on}});
}

void computer_rotate(MonitorHandle monitor, u16 degrees) {
    request_send(
        (Request){.kind = REQUEST_ROTATE, .monitor = monitor, .rotate = {.degrees = degrees}});
}

void computer_hide_taskbar(bool on) {
    request_send((Request){.kind = REQUEST_TASKBAR, .taskbar = {.on = on}});
}

void computer_set_theme(OsThemes theme) {
    request_send((Request){.kind = REQUEST_THEME, .theme = theme});
}

void computer_list_color_profiles(void) {
    request_send((Request){.kind = REQUEST_LIST_COLOR_PROFILES});
}

void computer_install_color_profile(const char *path) {
    Request r = {.kind = REQUEST_INSTALL_COLOR_PROFILE};
    r.install_color_profile.path = str_dup(&r.arena, path);
    request_send(r);
}

Notice computer_start_at_sign_in(ComputerView *v, bool on) {
    Err err;
    if (!autostart_set(on, &err))
        return notice_error("Couldn't change launch at login: %s", err.msg);
    v->starts_at_sign_in = autostart_enabled();
    return (Notice){0};
}
