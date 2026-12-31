// What a person changes on monitors. The result is on screen at once, and the service gets a
// request. All but the first two are about the active monitor.
#pragma once
#include "monitors_view.h"
#include "notice.h"

// `keep`: it becomes what "Revert" goes back to.
void monitors_edit(MonitorsView *v, MonitorHandle monitor, Edit edit, bool keep);
// The active one goes to `value`. All move by the same amount, so one that was darker stays darker.
void monitors_edit_all_brightness(MonitorsView *v, i32 value, bool keep);
// In the monitor's own steps, not in percent. It is kept. `all`: not only the active one.
void monitors_step_brightness(const MonitorsView *v, int steps, bool all);
void monitors_standby(MonitorsView *v);
// Red, green and blue can only be changed while Color Temperature is set to User.
void monitors_choose_user_temperature(MonitorsView *v);

void monitors_revert_all(MonitorsView *v);
void monitors_keep(MonitorsView *v);
void monitors_compare(const MonitorsView *v, bool show_saved);
// Puts the edited values back on every monitor that shows the saved ones, before the program ends.
void monitors_end_comparing(const MonitorsView *v);

// Into a folder of the person's choice. `url` is that of a FirmwareCheck.
void monitors_download_firmware(const MonitorsView *v, const char *url, const char *folder);
Notice monitors_save_color_report(const MonitorsView *v, const char *serial, const char *path);
