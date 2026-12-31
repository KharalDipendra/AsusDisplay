// Draws every widget in every palette without a window. "gallery FOLDER [SCALE]" saves the pictures
// there as .ppm files to look at; without arguments it only checks that all of it can be drawn.
#include "base/error.h"
#include "base/text.h"
#include "app/words.h"
#include "saved/appearance.h"
#include "desktop/clipboard.h"
#include "ui/run.h"
#include "ui/shell.h"
#include <stdio.h>
#include <stdlib.h>

static Ui *ui;

enum { POINTS_WIDE = 1060, POINTS_HIGH = 740 };

static struct {
    u32 *pixels;
    int width, height;
    float scale;
} picture;

// Stand-ins for the desktop.
char *clipboard_get(Arena *a) {
    return str_dup(a, "pasted");
}
void clipboard_set(const char *text) {
    (void)text;
}

// ---- the window around every page

static const struct {
    const char *id, *label;
    Icon icon;
} nav[] = {
    {"profiles", "Profiles", ICON_LAYERS},
    {"hotkeys", "HotKeys", ICON_KEYBOARD},
    {"settings", "Settings", ICON_GEAR},
};

static void window_begin(const char *page, bool monitors) {
    ui_title_bar(ui, "AsusDisplay", false);
    if (monitors) {
        ui_monitor_tab(ui, "tab-0", "PG32UCDM", "OLED · DP-1", ui_colors(ui)->accent, true);
        ui_monitor_tab(ui, "tab-1", "PA279CRV", "ProArt · HDMI-1", ui_colors(ui)->foam, false);
    }
    ui_title_bar_right(ui);
    if (monitors) ui_toolbar_button(ui, "identify", ICON_IDENTIFY, "Identify");
    ui_toolbar_button(ui, "rescan", ICON_REFRESH, "Rescan");
    ui_end(ui);
    ui_window_body(ui);
    ui_sidebar(ui);
    ui_sidebar_heading(ui, "Active Monitor", monitors ? "PG32UCDM" : NULL);
    ui_nav_item(ui, "picture", ICON_SUN, "Picture", str_eq(page, "picture"));
    ui_sidebar_line(ui);
    ui_sidebar_heading(ui, "App", NULL);
    for (size_t i = 0; i < COUNT(nav); i++)
        ui_nav_item(ui, nav[i].id, nav[i].icon, nav[i].label, str_eq(page, nav[i].id));
    ui_end(ui);
    ui_content(ui);
}
static void window_end(void) {
    ui_end(ui);
    ui_end(ui);
}

// ---- pages

static void settings_page(void) {
    window_begin("settings", false);
    ui_page(ui, "settings", "Settings");
    ui_card(ui, "Appearance & Language");
    static bool sync_osd, autostart, sync;
    static int theme, rendering, language, idle, idle_level = 10;
    Option themes[THEME_COUNT], renderings[TEXT_RENDERING_COUNT], languages[LANGUAGE_COUNT];
    for (int i = 0; i < THEME_COUNT; i++)
        themes[i] = (Option){i, theme_label((Theme)i)};
    for (int i = 0; i < TEXT_RENDERING_COUNT; i++)
        renderings[i] = (Option){i, text_rendering_label((TextRendering)i)};
    for (int i = 0; i < LANGUAGE_COUNT; i++)
        languages[i] = (Option){i, language_label((Language)i)};
    ui_segmented_row(ui, "app-theme", "App Theme",
                     hint("Auto matches ROG, ProArt, or Standard to the active monitor."),
                     OPTIONS(themes), &theme, false);

    ui_segmented_row(
        ui, "text-rendering", "Text Rendering",
        hint("Smooth avoids color fringing on OLED and dark themes; ClearType uses LCD subpixels."),
        OPTIONS(renderings), &rendering, false);
    ui_dropdown_row(ui, "language", "Language",
                    hint("UI display language across navigation and settings."), OPTIONS(languages),
                    &language, NULL, false);
    ui_switch_row(ui, "sync-osd", "Sync Monitor OSD Language",
                  hint("Updates the monitor's own OSD menu language when changing app language."),
                  &sync_osd, false);
    ui_end(ui);
    ui_card(ui, "Behavior & Power");
    ui_switch_row(ui, "autostart", "Launch at login",
                  hint("Starts AsusDisplay in the system tray when you sign in."), &autostart,
                  false);
    ui_switch_row(
        ui, "sync", "Sync brightness across monitors",
        hint("Adjusts all monitors together while keeping each monitor's brightness offset."),
        &sync, false);
    static const Option minutes[] = {{0, "Off"}, {5, "5m"}, {10, "10m"}, {15, "15m"}, {30, "30m"}};
    ui_segmented_row(
        ui, "idle", "Idle dimming (OLED)",
        hint("Dims screens when away without triggering display sleep, then restores on input."),
        OPTIONS(minutes), &idle, false);
    ui_slider_row(ui, "idle-level", "Idle dim target brightness",
                  hint("Enable idle dimming above to adjust target brightness."), &idle_level, 50,
                  NULL, true);
    ui_end(ui);
    ui_end(ui);
    window_end();
}

static void rows_page(void) {
    static int brightness = 72, contrast = 50, gamma = 22, no_preset = -1, preset = 18;
    static bool on = true;
    window_begin("picture", true);
    ui_page(ui, "picture", "Picture");
    ui_card(ui, "Rows");
    ui_slider_row(ui, "brightness", "Brightness", NO_HINT, &brightness, 100, NULL, false);
    ui_slider_row(ui, "contrast", "Contrast", hint_warning("Fixed while HDR is on."), &contrast,
                  100, "50%", true);
    static const Option gammas[] = {{18, "1.8"}, {22, "2.2"}, {24, "2.4"}};
    ui_segmented_row(ui, "gamma", "Gamma", hint_error("The monitor did not answer."),
                     OPTIONS(gammas), &gamma, false);
    ui_dropdown_row(ui, "preset", "Preset", NO_HINT, OPTIONS(gammas), &no_preset, "Choose a preset",
                    false);
    ui_dropdown_row(ui, "preset-2", "Preset, disabled", NO_HINT, OPTIONS(gammas), &preset, NULL,
                    true);
    ui_row_badged(ui, "Black Equalizer", hint("Lifts dark areas."), "Unsaved", ui_colors(ui)->gold);
    ui_hbox(ui, 6);
    ui_icon_button(ui, "undo", ICON_UNDO, false);
    ui_icon_button(ui, "undo-off", ICON_UNDO, true);
    ui_switch(ui, "equalizer", &on, false);
    ui_switch(ui, "equalizer-off", &on, true);
    ui_end(ui);
    ui_end(ui);
    ui_dim(ui, true);
    ui_value_row(ui, "Firmware", hint("A dimmed row."), "MCM106", ui_colors(ui)->subtle);
    ui_end(ui);
    ui_row(ui, "Buttons", NO_HINT);
    ui_hbox(ui, 6);
    ui_button(ui, "normal", "Normal", BUTTON_NORMAL, false);
    ui_button(ui, "primary", "Primary", BUTTON_PRIMARY, false);
    ui_button(ui, "danger", "Danger", BUTTON_DANGER, false);
    ui_button(ui, "off", "Disabled", BUTTON_NORMAL, true);
    ui_end(ui);
    ui_end(ui);
    ui_end(ui);
    ui_end(ui);
    ui_footer(ui);
    ui_banner(ui, ui_colors(ui)->gold, ui_colors(ui)->border_control, "3 changed settings",
              "Applied live — keep as your new baseline or revert.");
    ui_button(ui, "revert", "Revert all", BUTTON_NORMAL, false);
    ui_button(ui, "keep", "Keep", BUTTON_PRIMARY, false);
    ui_end(ui);
    ui_end(ui);
    window_end();
    ui_toast(ui, "toast", "Brightness set to 72 on PG32UCDM.", false, "Undo", 84);
}

static void icon_card(void) {
    ui_card(ui, "Icons, badges and swatches");
    ui_card_item(ui);
    ui_hbox_wrap(ui, 12);
    for (int icon = ICON_LOGO; icon < ICON_COUNT; icon++)
        ui_icon(ui, (Icon)icon, 20, ui_colors(ui)->text);
    ui_end(ui);
    ui_end(ui);
    ui_card_item(ui);
    ui_hbox(ui, 6);
    ui_badge(ui, "OLED", ui_colors(ui)->accent);
    ui_badge(ui, "240 Hz", ui_colors(ui)->foam);
    ui_badge(ui, "Warning", ui_colors(ui)->gold);
    ui_badge(ui, "Lost", ui_colors(ui)->love);
    ui_end(ui);
    ui_hbox(ui, 8);
    static const Color colors[] = {0xffff0000, 0xffffa500, 0xffffff00, 0xff00ff00,
                                   0xff00ffff, 0xff0000ff, 0xffff00ff, 0xffffffff};
    for (size_t i = 0; i < COUNT(colors); i++)
        ui_swatch(ui, ui_fmt(ui, "swatch-%zu", i), colors[i], i == 2);
    ui_end(ui);
    ui_end(ui);
    ui_end(ui);
}

static void fields_page(void) {
    static TextField empty, filled, long_text;
    if (!filled.text[0]) {
        text_field_set(&filled, "Night, 日本語 и Ελληνικά");
        text_field_set(
            &long_text,
            "A long text that does not fit into the field, so that only its beginning can be seen until it is edited");
    }
    window_begin("profiles", true);
    ui_page(ui, "profiles", "Fields and texts");
    ui_message(
        ui, "No monitors found",
        "Make sure DDC/CI is turned on in your monitor's menu (usually under System Setup), then rescan.");
    ui_message_button(ui, "message-rescan", "Rescan");
    ui_end(ui);
    icon_card();
    ui_card(ui, "Fields");
    ui_card_item(ui);
    ui_text_field(ui, "empty", &empty, "Profile name, e.g. Night", false);
    ui_text_field(ui, "filled", &filled, "", false);
    ui_button(ui, "save", "Save", BUTTON_PRIMARY, false);
    ui_end(ui);
    ui_card_item(ui);
    ui_text_field(ui, "long", &long_text, "", false);
    ui_text_field(ui, "disabled", &empty, "Not now", true);
    ui_end(ui);
    ui_end(ui);
    ui_card(ui, "Languages");
    for (int i = 0; i < LANGUAGE_COUNT; i += 2) {
        ui_value_row(ui, language_label((Language)i), hint(word_in((Language)i, WORD_PREFERENCES)),
                     language_id((Language)i), ui_colors(ui)->subtle);
    }
    ui_end(ui);
    ui_end(ui);
    window_end();
    ui_toast(
        ui, "toast",
        "The monitor stopped answering. This is a longer message that needs a second line to be told in full.",
        true, NULL, 0);
}

static void dialog_page(void) {
    rows_page();
    ui_dialog(
        ui, "quit", 440, "Keep monitor changes?",
        "Changed on PG32UCDM (3). Your monitor already has these applied — keep them or revert before quitting?");
    ui_dialog_buttons(ui);
    ui_button(ui, "cancel", "Cancel", BUTTON_NORMAL, false);
    ui_button(ui, "quit-revert", "Revert & Quit", BUTTON_DANGER, false);
    ui_button(ui, "quit-keep", "Keep & Quit", BUTTON_PRIMARY, false);
    ui_end(ui);
    ui_end(ui);
}

// The dropdown is the first thing on the page: there a press at one place finds it with the fonts
// of every system.
static void menu_page(void) {
    window_begin("settings", false);
    ui_page(ui, "menu", "Menu");
    static int language;
    ui_card(ui, "Language");
    Option languages[LANGUAGE_COUNT];
    for (int i = 0; i < LANGUAGE_COUNT; i++)
        languages[i] = (Option){i, language_label((Language)i)};
    ui_dropdown_row(ui, "language", "Language", NO_HINT, OPTIONS(languages), &language, NULL,
                    false);
    ui_end(ui);
    ui_end(ui);
    window_end();
}

static const struct {
    const char *name;
    void (*draw)(void);
    bool menu;
} pages[] = {
    {"settings", settings_page, false}, {"rows", rows_page, false}, {"fields", fields_page, false},
    {"dialog", dialog_page, false},     {"menu", menu_page, true},
};

static const char *const palette_names[PALETTE_COUNT] = {
    [PALETTE_ROSE_PINE] = "rose-pine",
    [PALETTE_ROSE_PINE_LIGHT] = "rose-pine-light",
    [PALETTE_ROG] = "rog",
    [PALETTE_STANDARD] = "standard",
    [PALETTE_PROART] = "proart"};

// ---- running it

static size_t draw_until_idle(void (*page)(void)) {
    size_t painted = 0;
    for (int i = 0; i < 10 && ui_needs_frame(ui); i++) {
        ui_frame_begin(ui, picture.width, picture.height, picture.scale);
        page();
        painted += ui_frame_end(ui, picture.pixels, picture.width).count;
    }
    return painted;
}

static bool save(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "P6\n%d %d\n255\n", picture.width, picture.height);
    for (int i = 0; i < picture.width * picture.height; i++) {
        u32 p = picture.pixels[i];
        u8 rgb[3] = {(u8)(p >> 16), (u8)(p >> 8), (u8)p};
        fwrite(rgb, 1, 3, f);
    }
    return fclose(f) == 0;
}

static void press(int x, int y) {
    DesktopEvent e = {
        .kind = EV_MOUSE_DOWN,
        .mouse = {(int)((float)x * picture.scale), (int)((float)y * picture.scale), MOUSE_LEFT, 1}};
    ui_event(ui, &e);
    e.kind = EV_MOUSE_UP;
    ui_event(ui, &e);
}

int main(int argc, char **argv) {
    const char *folder = argc > 1 ? argv[1] : NULL;
    picture.scale = argc > 2 ? (float)atof(argv[2]) : 1;
    picture.width = (int)(POINTS_WIDE * picture.scale);
    picture.height = (int)(POINTS_HIGH * picture.scale);
    picture.pixels = malloc((size_t)picture.width * (size_t)picture.height * 4);
    Err err;
    ui = ui_new(&err);
    if (!picture.pixels || !ui) {
        printf("cannot start: %s\n", picture.pixels ? err.msg : "out of memory");
        return 1;
    }
    ui_set_text_style(ui, HAN_SIMPLIFIED, argc > 3);
    int failures = 0;
    for (int palette = 0; palette < PALETTE_COUNT; palette++) {
        ui_set_palette(ui, (PaletteName)palette);
        for (size_t i = 0; i < COUNT(pages); i++) {
            ui_repaint(ui);
            size_t painted = draw_until_idle(pages[i].draw);
            if (pages[i].menu) {
                press(900, 178);
                painted = draw_until_idle(pages[i].draw);
            }
            failures += !painted;
            if (!painted) printf("%s: nothing was drawn\n", pages[i].name);
            char path[1024];
            snprintf(path, sizeof path, "%s/%s-%s.ppm", folder ? folder : "",
                     palette_names[palette], pages[i].name);
            if (folder && !save(path)) failures++;
        }
    }
    ui_free(ui);
    free(picture.pixels);
    return failures != 0;
}
