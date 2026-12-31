// The settings of the operating system that the app shows: displays, HDR, theme, taskbar, colour
// profiles and starting at sign-in.
#pragma once
#include "notice.h"
#include "service/channel.h"

typedef struct {
    ComputerInfo info;
    // Full paths.
    const char *const *color_profiles;
    size_t color_profile_count;
    bool starts_at_sign_in;
    Arena info_arena, color_profiles_arena;
} ComputerView;

// Also the list of colour profiles.
void computer_take(ComputerView *v, Event *e);
void computer_release(ComputerView *v);

// What the system knows about a monitor, or NULL.
const OsDisplay *computer_display(const ComputerView *v, const MonitorInfo *monitor);
// The system sends this monitor HDR.
bool computer_sends_hdr(const ComputerView *v, const MonitorInfo *monitor);

// ---- what a person does. All but the last show when the service has looked again

void computer_read_again(void);
void computer_set_hdr(MonitorHandle monitor, bool on);
void computer_rotate(MonitorHandle monitor, u16 degrees);
void computer_hide_taskbar(bool on);
void computer_set_theme(OsThemes theme);
void computer_list_color_profiles(void);
void computer_install_color_profile(const char *path);
Notice computer_start_at_sign_in(ComputerView *v, bool on);
