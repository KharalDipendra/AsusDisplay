// The pages made of a monitor's own settings. The catalog says which there are; a row shows
// whichever control suits the kind of setting.
#include "monitor/firmware_version.h"
#include "pages.h"
#include "base/text.h"
#include <stdlib.h>
#include <string.h>

enum {
    SEGMENTS_MAX = 4,
    SEGMENTS_TEXT_MAX = 28
}; // more choices than fit side by side go in a menu

bool feature_usable(const FeatureState *f) {
    return f && !feature_locked(f);
}

// ---- one setting

static bool offers(const FeatureState *f, const char *choice) {
    return feature_choice_named(f, choice) != NULL;
}

static Hint feature_hint(const FeatureState *f) {
    return feature_locked(f) ? hint_warning(f->lock_text)
           : f->def.note     ? hint(f->def.note)
                             : NO_HINT;
}

static void open_feature_row(const FeatureState *f, Hint h) {
    ui_row_badged(f->def.label, h, feature_pending(f) ? "Syncing…" : NULL, palette->foam);
}

static bool is_on_off(const Choice *const *choices, size_t count) {
    if (count != 2) return false;
    const char *one = choices[0]->name, *other = choices[1]->name;
    return (str_eq(one, "off") && str_eq(other, "on"))
           || (str_eq(one, "on") && str_eq(other, "off"));
}

static void arrow_button(App *a, const FeatureState *f, const char *arrow, const char *direction) {
    if (ui_button(direction, arrow, BUTTON_NORMAL, feature_locked(f) || !offers(f, direction)))
        app_set(a, f->def.key, direction);
}

static void arrows(App *a, const FeatureState *f) {
    ui_box((Box){.axis = DOWN, .gap = SPACE_1, .align = ALIGN_CENTER});
    arrow_button(a, f, "↑", "up");
    ui_hbox(SPACE_1);
    arrow_button(a, f, "←", "left");
    ui_space(28, 0);
    arrow_button(a, f, "→", "right");
    ui_end();
    arrow_button(a, f, "↓", "down");
    ui_end();
}

static void choice_control(App *a, const FeatureState *f, const Choice *const *choices,
                           size_t count) {
    Option options[MAX_CHOICES];
    size_t text = 0;
    for (size_t i = 0; i < count; i++) {
        options[i] = (Option){choices[i]->name, choices[i]->label};
        text += strlen(choices[i]->label);
    }
    bool side_by_side = count <= SEGMENTS_MAX && text <= SEGMENTS_TEXT_MAX;
    int pick = side_by_side
                   ? ui_segmented(f->def.key, options, count, f->selected, feature_locked(f))
                   : ui_dropdown(f->def.key, options, count, f->selected, feature_locked(f),
                                 DROPDOWN_WIDTH, NULL);
    if (pick >= 0) app_set(a, f->def.key, options[pick].value);
}

// "62 nits (step 60 / 198)": there is only room for the first part.
static const char *readout(const FeatureState *f) {
    if (!feature_has_scaled_text(f)) return NULL;
    const char *more = strstr(f->text, " (");
    return more ? str_dupn(ui_arena(), f->text, (size_t)(more - f->text)) : f->text;
}

static void feature_control(App *a, const FeatureState *f) {
    const char *key = f->def.key;
    bool locked = feature_locked(f);
    const Choice *choices[MAX_CHOICES];
    size_t count = feature_choices(f, choices);
    if (f->def.force && f->def.kind == KIND_TOGGLE) {
        const char *label = ui_fmt("Run %s…",
                                   str_eq(key, "pixel-cleaning") ? "Pixel Cleaning" : f->def.label);
        if (ui_button(key, label, BUTTON_DANGER, locked)) app_set(a, key, "on");
        return;
    }
    if (str_eq(key, "gameplus-position")) {
        arrows(a, f);
        return;
    }
    switch ((Kind)f->def.kind) {
    case KIND_CONTINUOUS: {
        int value = ui_slider(key, f->current, f->max, readout(f), locked);
        if (value >= 0) app_set_number(a, key, (u16)value);
        break;
    }
    case KIND_TOGGLE:
        if (ui_switch(key, f->on, locked)) app_set(a, key, f->on ? "off" : "on");
        break;
    case KIND_ENUM:
        if (is_on_off(choices, count)) {
            bool on = str_eq(f->selected, "on");
            if (ui_switch(key, on, locked)) app_set(a, key, on ? "off" : "on");
        } else {
            choice_control(a, f, choices, count);
        }
        break;
    case KIND_ACTION: {
        ui_hbox_wrap(6);
        const char *pressed = NULL;
        for (size_t i = 0; i < count; i++) {
            const char *id = ui_fmt("%s-%s", key, choices[i]->name);
            if (ui_button(id, choices[i]->label, f->def.force ? BUTTON_DANGER : BUTTON_NORMAL,
                          locked))
                pressed = choices[i]->name;
        }
        ui_end();
        if (pressed) app_set(a, key, pressed);
        break;
    }
    case KIND_INFO: ui_text_line(f->text, TYPE_BODY, WEIGHT_REGULAR, palette->subtle); break;
    }
}

static void feature_row(App *a, const FeatureState *f) {
    const char *key = f->def.key;
    open_feature_row(f, feature_hint(f));
    if (f->lock == LOCK_COLOR_TEMP) {
        ui_hbox_wrap(SPACE_2);
        if (ui_button(ui_fmt("%s-switch-user", key), "Switch to User", BUTTON_PRIMARY, false))
            app_set(a, "color-temp", "user");
        feature_control(a, f);
        ui_end();
    } else if (app_feature_undoable(a, a->active, key)) {
        bool undo = false;
        ui_hbox(SPACE_2);
        // The place for the button is always there, so the control does not move away under the
        // mouse when the button appears.
        ui_box((Box){.width = CONTROL_HEIGHT, .height = CONTROL_HEIGHT, .rigid = true});
        if (app_feature_changed(a, a->active, f))
            undo = ui_icon_button(ui_fmt("%s-undo", key), ICON_UNDO, false);
        ui_end();
        feature_control(a, f);
        ui_end();
        if (undo) app_revert(a, key);
    } else {
        feature_control(a, f);
    }
    ui_end();
}

// ---- which settings go where

typedef struct {
    const FeatureState *at[MAX_FEATURES];
    size_t count;
} FeatureList;

static FeatureList features_on(App *a, Page page) {
    FeatureList list = {.count = 0};
    const AppMonitor *m = app_monitor(a);
    for (size_t i = 0; m && i < m->feature_count && list.count < COUNT(list.at); i++) {
        const FeatureState *f = &m->features[i];
        if (feature_page(&f->def) == page && !feature_hidden(&f->def)) list.at[list.count++] = f;
    }
    return list;
}

static const FeatureState *named(const FeatureList *list, const char *key) {
    for (size_t i = 0; i < list->count; i++)
        if (str_eq(list->at[i]->def.key, key)) return list->at[i];
    return NULL;
}

// A card for each heading, in the order the headings first come up.
static void section_cards(App *a, Page page) {
    FeatureList list = features_on(a, page);
    for (size_t first = 0; first < list.count; first++) {
        const char *section = feature_section(&list.at[first]->def);
        bool done = false;
        for (size_t i = 0; i < first; i++)
            done |= str_eq(feature_section(&list.at[i]->def), section);
        if (done) continue;
        ui_card(str_eq(section, page_label(page, LANGUAGE_EN)) ? NULL : section);
        for (size_t i = first; i < list.count; i++)
            if (str_eq(feature_section(&list.at[i]->def), section)) feature_row(a, list.at[i]);
        ui_end();
    }
}

// ---- Picture

static const char *const quick_keys[] = {"mode", "brightness", "contrast"};

static bool is_quick(const FeatureState *f) {
    for (size_t i = 0; i < COUNT(quick_keys); i++)
        if (str_eq(f->def.key, quick_keys[i])) return true;
    return false;
}

// The settings about HDR have a card of their own.
static bool is_tuning(const FeatureState *f) {
    return !is_quick(f) && !str_eq(f->def.group, "HDR");
}

static void hdr_mode_row(App *a, const FeatureState *f) {
    const Choice *choices[MAX_CHOICES];
    size_t all = feature_choices(f, choices), count = 0;
    Option options[MAX_CHOICES];
    for (size_t i = 0; i < all; i++) {
        if (choices[i]->raw != 0 && !str_eq(choices[i]->name, "off"))
            options[count++] = (Option){choices[i]->name, choices[i]->label};
    }
    bool off = str_eq(f->selected, "off"), no_signal = f->lock == LOCK_NO_HDR_SIGNAL || off;
    bool explain = no_signal && !feature_locked(f);
    open_feature_row(
        f, explain ? hint_warning("Enable OS HDR or send an HDR signal to select an HDR mode.")
                   : feature_hint(f));
    int pick = ui_dropdown("hdr", options, count, off ? NULL : f->selected,
                           feature_locked(f) || no_signal || !count, DROPDOWN_WIDTH,
                           "No HDR signal");
    ui_end();
    if (pick >= 0) app_set(a, "hdr", options[pick].value);
}

static void hdr_card(App *a, const FeatureList *list) {
    const OsDisplay *os = app_os_display(a);
    const FeatureState *mode = named(list, "hdr"), *preview = named(list, "hdr-preview");
    if (!os && !mode && !preview) return;
    ui_card("HDR");
    if (os) {
        bool on = os->hdr_enabled;
        const char *about = os->hdr_supported ? "Toggles Windows/KDE HDR output for this display."
                                              : "OS reports HDR unsupported on this output.";
        if (ui_switch_row("os-hdr", "OS HDR", hint(about), on, !os->hdr_supported))
            app_os_hdr(a, !on);
    }
    if (mode) hdr_mode_row(a, mode);
    if (preview) feature_row(a, preview);
    ui_end();
}

static void compare_card(App *a) {
    const AppMonitor *active = app_monitor(a);
    size_t same = 0;
    for (size_t i = 0; i < a->monitor_count; i++)
        same += str_eqi(a->monitors[i].model, active->model);
    bool comparing = active->comparing;
    ui_card("Compare & Sync");
    if (ui_button_row(
            "compare-toggle", "Before / After Compare",
            hint(
                "Temporarily preview your saved baseline, or flip back to compare with your recent edits."),
            comparing ? "Restore Edited" : "Preview Saved",
            comparing ? BUTTON_PRIMARY : BUTTON_NORMAL, false))
        app_compare(a, !comparing);
    if (same > 1
        && ui_flip_row(
            "mode-sync", "Same-model Mode Sync",
            hint(
                "Replicates Picture/Color changes and Reset across connected monitors of the same model."),
            &a->settings.mode_sync, false))
        app_settings_changed(a);
    ui_end();
}

static void picture_cards(App *a) {
    FeatureList list = features_on(a, PAGE_PICTURE);
    size_t quick = 0, tuning = 0;
    for (size_t i = 0; i < list.count; i++) {
        quick += is_quick(list.at[i]);
        tuning += is_tuning(list.at[i]);
    }
    if (quick) {
        ui_card("Quick Picture");
        for (size_t i = 0; i < COUNT(quick_keys); i++) {
            const FeatureState *f = named(&list, quick_keys[i]);
            if (f) feature_row(a, f);
        }
        ui_end();
    }
    if (tuning) {
        ui_card("Image Tuning");
        for (size_t i = 0; i < list.count; i++)
            if (is_tuning(list.at[i])) feature_row(a, list.at[i]);
        ui_end();
    }
    hdr_card(a, &list);
    compare_card(a);
}

// ---- OLED

static void oled_cards(App *a) {
#ifdef _WIN32
    const char *about = "Dims everything behind your active window to reduce OLED wear.";
    bool can_dim = true;
#else
    const char *about =
        "Overlay dimmer requires Windows or an X11 compositor; Wayland restricts global overlays.";
    bool can_dim = false;
#endif
    const FeatureState *usage = app_feature(a, "usage-hours");
    ui_card("Panel Usage & Target Mode");
    if (feature_usable(usage))
        ui_value_row("Panel usage time", hint("Reported directly by the monitor."), usage->text,
                     palette->text);
    if (ui_flip_row("oled-target-mode", "OLED Target Mode", hint(about), &a->settings.target_mode,
                    !can_dim))
        app_settings_changed(a);
    ui_end();

    FeatureList list = features_on(a, PAGE_OLED);
    const FeatureState *cleaning = named(&list, "pixel-cleaning");
    if (list.count > (cleaning ? 1u : 0u)) {
        ui_card("Protection");
        for (size_t i = 0; i < list.count; i++)
            if (list.at[i] != cleaning) feature_row(a, list.at[i]);
        ui_end();
    }
    if (cleaning) {
        ui_card("Panel Maintenance");
        feature_row(a, cleaning);
        ui_end();
    }
}

// ---- System

static void remote_button(App *a, const FeatureState *osd, const char *label, const char *key,
                          ButtonKind kind) {
    if (ui_button(ui_fmt("osd-%s", key), label, kind, !offers(osd, key))) app_set(a, "osd", key);
}

static void remote_card(App *a, const FeatureState *osd) {
    ui_card("On-Screen Menu Remote");
    ui_row("Menu", hint("Open or dismiss the monitor's own OSD menu."));
    ui_hbox_wrap(6);
    remote_button(a, osd, "Menu", "show", BUTTON_PRIMARY);
    remote_button(a, osd, "Back", "back", BUTTON_NORMAL);
    remote_button(a, osd, "Close", "close", BUTTON_NORMAL);
    ui_end();
    ui_end();

    ui_row("Navigation", hint("Move through the OSD without reaching behind the monitor."));
    ui_box((Box){.axis = DOWN, .gap = 6, .align = ALIGN_CENTER});
    remote_button(a, osd, "Up", "up", BUTTON_NORMAL);
    ui_hbox(6);
    remote_button(a, osd, "Left", "left", BUTTON_NORMAL);
    remote_button(a, osd, "Enter", "enter", BUTTON_PRIMARY);
    remote_button(a, osd, "Right", "right", BUTTON_NORMAL);
    ui_end();
    remote_button(a, osd, "Down", "down", BUTTON_NORMAL);
    ui_end();
    ui_end();

    ui_row("Quick Keys",
           hint("Trigger monitor input, QuickFit, shortcuts, or ProArt self-calibration."));
    ui_hbox_wrap(6);
    remote_button(a, osd, "Input", "input", BUTTON_NORMAL);
    remote_button(a, osd, "QuickFit", "quickfit", BUTTON_NORMAL);
    remote_button(a, osd, "Shortcut 1", "shortcut1", BUTTON_NORMAL);
    remote_button(a, osd, "Shortcut 2", "shortcut2", BUTTON_NORMAL);
    if (offers(osd, "self-calibration"))
        remote_button(a, osd, "Self Calibration", "self-calibration", BUTTON_PRIMARY);
    ui_end();
    ui_end();
    ui_end();
}

static const char *firmware_text(const FirmwareCheck *c) {
    if (!c) return "Checks public ASUS CDN for newer scalar/MCU firmware.";
    if (!c->up_to_date) return ui_fmt("Update available: MCM%u", c->newest.version);
    char installed[12];
    firmware_label(c->installed.version, installed);
    return ui_fmt("Up to date (%s)", installed);
}

static void device_card(App *a) {
    const AppMonitor *m = app_monitor(a);
    const OsDisplay *os = app_os_display(a);
    const char *resolution = os ? ui_fmt("%u×%u @ %uHz (%u°)", os->width, os->height,
                                         os->refresh_hz, os->orientation)
                                : "–";
    ui_card("Device Info & Firmware");
    ui_value_row("Resolution & Refresh", hint(ui_fmt("Serial: %s", m->serial ? m->serial : "–")),
                 resolution, palette->text);
    ui_row("Monitor Firmware Update", hint(firmware_text(m->firmware)));
    ui_hbox(6);
    if (ui_button("fw-check", "Check Update", BUTTON_PRIMARY, false)) app_check_firmware(a);
    if (m->firmware && m->firmware->url
        && ui_button("fw-dl", "Download ZIP…", BUTTON_NORMAL, false))
        files_ask(FILES_FIRMWARE_FOLDER, m->firmware->url, NULL);
    ui_end();
    ui_end();
    ui_end();
}

static void os_card(App *a) {
    static const Option angles[] = {{"0", "0°"}, {"90", "90°"}, {"180", "180°"}, {"270", "270°"}};
    const OsDisplay *os = app_os_display(a);
    ui_card("OS Integration & Rotation");
    int angle = ui_segmented_row(
        "os-rotate", "Display Orientation",
        hint("Manually rotate the active monitor via OS display settings."), angles, COUNT(angles),
        os ? ui_fmt("%u", os->orientation) : NULL, false);
    if (angle >= 0) app_os_rotate(a, (u16)atoi(angles[angle].value));
    if (ui_flip_row(
            "sys-auto-rotate", "Auto-Rotate",
            hint("Automatically rotates when pivoting supported ProArt or ZenScreen monitors."),
            &a->settings.auto_rotate, false))
        app_settings_changed(a);
#ifdef _WIN32
    if (ui_switch_row("os-taskbar-hide", "Windows Taskbar Auto-Hide",
                      hint("Reduces static taskbar burn-in risk on OLED monitors."),
                      a->taskbar_autohide, false))
        app_os_taskbar_autohide(a, !a->taskbar_autohide);
#endif
    OsThemes now = a->os_themes;
    ui_row("OS Light / Dark Theme", hint("Toggles Windows Personalize or GNOME/KDE dark mode."));
    ui_hbox(SPACE_2);
    if (ui_button("os-sys-theme", now.system_light ? "System: Light" : "System: Dark",
                  BUTTON_NORMAL, false))
        app_os_themes(a, !now.system_light, now.app_light);
    if (ui_button("os-app-theme", now.app_light ? "Apps: Light" : "Apps: Dark", BUTTON_NORMAL,
                  false))
        app_os_themes(a, now.system_light, !now.app_light);
    if (ui_button("os-refresh", "Refresh", BUTTON_NORMAL, false)) app_os_refresh(a);
    ui_end();
    ui_end();
    ui_end();
}

// ---- all of them

static void updating_note(void) {
    ui_box((Box){.axis = ACROSS,
                 .gap = SPACE_2,
                 .align = ALIGN_CENTER,
                 .pad = PAD(SPACE_4, SPACE_2),
                 .radius = RADIUS_MD,
                 .fill = palette->surface,
                 .border = palette->border_subtle,
                 .border_width = 1});
    ui_dot(7, palette->foam);
    ui_text_line("Updating controls…", TYPE_NUM, WEIGHT_REGULAR, palette->foam);
    ui_end();
}

void feature_page_cards(App *a, Page page) {
    bool shows_modes = page == PAGE_PICTURE || page == PAGE_COLOR || page == PAGE_GAMING
                       || page == PAGE_OLED;
    if (shows_modes && app_monitor(a)->reloading_mode) updating_note();
    if (page == PAGE_PICTURE)
        picture_cards(a);
    else if (page == PAGE_OLED)
        oled_cards(a);
    else
        section_cards(a, page);
    if (page != PAGE_SYSTEM) return;
    const FeatureState *osd = app_feature(a, "osd");
    if (osd) remote_card(a, osd);
    device_card(a);
    os_card(a);
}
