// The System page: the monitor's other settings, a remote for its own menu, its firmware, and what
// the operating system can do with its picture.
#include "setting_rows.h"
#include "pages.h"

// ---- the monitor's own menu

typedef struct {
    MenuKey key;
    const char *label;
    ButtonKind kind;
} RemoteButton;

static void remote_button(Ui *ui, App *a, const Row *keys, RemoteButton b) {
    bool missing = !row_has_choice(keys, b.key);
    if (ui_button(ui, ui_fmt(ui, "menu-key-%d", b.key), b.label, b.kind, missing))
        app_edit(a, SETTING_OSD_KEYS, b.key);
}

static void remote_card(Ui *ui, App *a, const Row *keys) {
    ui_card(ui, "On-Screen Menu Remote");
    ui_row(ui, "Menu", hint("Open or dismiss the monitor's own OSD menu."));
    ui_hbox_wrap(ui, 6);
    remote_button(ui, a, keys, (RemoteButton){MENU_OPEN, "Menu", BUTTON_PRIMARY});
    remote_button(ui, a, keys, (RemoteButton){MENU_BACK, "Back", BUTTON_NORMAL});
    remote_button(ui, a, keys, (RemoteButton){MENU_CLOSE, "Close", BUTTON_NORMAL});
    ui_end(ui);
    ui_end(ui);

    ui_row(ui, "Navigation", hint("Move through the OSD without reaching behind the monitor."));
    ui_vbox(ui, 6);
    remote_button(ui, a, keys, (RemoteButton){MENU_UP, "Up", BUTTON_NORMAL});
    ui_hbox(ui, 6);
    remote_button(ui, a, keys, (RemoteButton){MENU_LEFT, "Left", BUTTON_NORMAL});
    remote_button(ui, a, keys, (RemoteButton){MENU_ENTER, "Enter", BUTTON_PRIMARY});
    remote_button(ui, a, keys, (RemoteButton){MENU_RIGHT, "Right", BUTTON_NORMAL});
    ui_end(ui);
    remote_button(ui, a, keys, (RemoteButton){MENU_DOWN, "Down", BUTTON_NORMAL});
    ui_end(ui);
    ui_end(ui);

    ui_row(ui, "Quick Keys",
           hint("Trigger monitor input, QuickFit, shortcuts, or ProArt self-calibration."));
    ui_hbox_wrap(ui, 6);
    remote_button(ui, a, keys, (RemoteButton){MENU_INPUT, "Input", BUTTON_NORMAL});
    remote_button(ui, a, keys, (RemoteButton){MENU_QUICKFIT, "QuickFit", BUTTON_NORMAL});
    remote_button(ui, a, keys, (RemoteButton){MENU_SHORTCUT_1, "Shortcut 1", BUTTON_NORMAL});
    remote_button(ui, a, keys, (RemoteButton){MENU_SHORTCUT_2, "Shortcut 2", BUTTON_NORMAL});
    if (row_has_choice(keys, MENU_CALIBRATE))
        remote_button(ui, a, keys,
                      (RemoteButton){MENU_CALIBRATE, "Self Calibration", BUTTON_PRIMARY});
    ui_end(ui);
    ui_end(ui);
    ui_end(ui);
}

// ---- what it is, and its firmware

static const char *firmware_text(Ui *ui, const FirmwareCheck *check) {
    if (!check) return "Checks public ASUS CDN for newer scalar/MCU firmware.";
    if (!check->up_to_date) return ui_fmt(ui, "Update available: MCM%u", check->newest.version);
    char installed[12];
    firmware_label(check->installed.version, installed);
    return ui_fmt(ui, "Up to date (%s)", installed);
}

static void firmware_row(Ui *ui, const MonitorsView *v, FileErrand *errand) {
    const FirmwareCheck *check = monitors_active(v)->firmware;
    ui_row(ui, "Monitor Firmware Update", hint(firmware_text(ui, check)));
    ui_hbox(ui, 6);
    if (ui_button(ui, "fw-check", "Check Update", BUTTON_PRIMARY, false))
        monitors_ask(v, REQUEST_CHECK_FIRMWARE);
    if (check && check->url && ui_button(ui, "fw-dl", "Download ZIP…", BUTTON_NORMAL, false))
        pick_firmware_folder(errand, check->url);
    ui_end(ui);
    ui_end(ui);
}

static void device_card(Ui *ui, const App *a, FileErrand *errand) {
    const MonitorInfo *info = &monitors_active(&a->monitors)->info;
    const OsDisplay *d = computer_display(&a->computer, info);
    const char *resolution = "–", *serial = info->serial;
    if (d)
        resolution = ui_fmt(ui, "%u×%u @ %uHz (%u°)", d->width, d->height, d->refresh_hz,
                            d->orientation);
    ui_card(ui, "Device Info & Firmware");
    ui_value_row(ui, "Resolution & Refresh", hint(ui_fmt(ui, "Serial: %s", serial ? serial : "–")),
                 resolution, ui_colors(ui)->text);
    firmware_row(ui, &a->monitors, errand);
    ui_end(ui);
}

// ---- the operating system

static void rotation_rows(Ui *ui, App *a) {
    static const Option ANGLES[] = {{0, "0°"}, {90, "90°"}, {180, "180°"}, {270, "270°"}};
    const OsDisplay *d = computer_display(&a->computer, &monitors_active(&a->monitors)->info);
    Preferences new = a->preferences;
    int angle = d ? d->orientation : -1;
    if (ui_segmented_row(ui, "os-rotate", "Display Orientation",
                         hint("Manually rotate the active monitor via OS display settings."),
                         OPTIONS(ANGLES), &angle, false))
        computer_rotate(a->monitors.active, (u16)angle);
    if (ui_switch_row(
            ui, "sys-auto-rotate", "Auto-Rotate",
            hint("Automatically rotates when pivoting supported ProArt or ZenScreen monitors."),
            &new.auto_rotate, false))
        app_set_preferences(a, &new);
}

static void taskbar_row(Ui *ui, bool hides) {
    if (ui_switch_row(ui, "os-taskbar-hide", "Windows Taskbar Auto-Hide",
                      hint("Reduces static taskbar burn-in risk on OLED monitors."), &hides, false))
        computer_hide_taskbar(hides);
}

static void theme_row(Ui *ui, OsThemes themes) {
    ui_row(ui, "OS Light / Dark Theme",
           hint("Toggles Windows Personalize or GNOME/KDE dark mode."));
    ui_hbox(ui, SPACE_2);
    if (ui_button(ui, "os-sys-theme", themes.system_light ? "System: Light" : "System: Dark",
                  BUTTON_NORMAL, false))
        computer_set_theme((OsThemes){!themes.system_light, themes.app_light});
    if (ui_button(ui, "os-app-theme", themes.app_light ? "Apps: Light" : "Apps: Dark",
                  BUTTON_NORMAL, false))
        computer_set_theme((OsThemes){themes.system_light, !themes.app_light});
    if (ui_button(ui, "os-refresh", "Refresh", BUTTON_NORMAL, false)) computer_read_again();
    ui_end(ui);
    ui_end(ui);
}

static void computer_card(Ui *ui, App *a) {
    ui_card(ui, "OS Integration & Rotation");
    rotation_rows(ui, a);
    if (a->computer.info.has_taskbar) taskbar_row(ui, a->computer.info.taskbar_hides);
    theme_row(ui, a->computer.info.themes);
    ui_end(ui);
}

void system_page(Ui *ui, App *a, FileErrand *errand) {
    const Row *keys = monitors_row(&a->monitors, SETTING_OSD_KEYS);
    plain_page(ui, a, PAGE_SYSTEM);
    if (keys) remote_card(ui, a, keys);
    device_card(ui, a, errand);
    computer_card(ui, a);
}
