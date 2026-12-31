// Draws every widget in every theme without a window. "gallery FOLDER [SCALE]" saves the pictures
// there as .ppm files to look at; without arguments it only checks that all of it can be drawn.
#include "base/error.h"
#include "base/text.h"
#include "ui/ui.h"
#include <stdio.h>
#include <stdlib.h>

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
    ui_title_bar("AsusDisplay", false);
    if (monitors) {
        ui_monitor_tab("tab-0", "PG32UCDM", "OLED · DP-1", palette->accent, true);
        ui_monitor_tab("tab-1", "PA279CRV", "ProArt · HDMI-1", palette->foam, false);
    }
    ui_title_bar_right();
    if (monitors) ui_toolbar_button("identify", ICON_IDENTIFY, "Identify");
    ui_toolbar_button("rescan", ICON_REFRESH, "Rescan");
    ui_end();
    ui_window_body();
    ui_sidebar();
    ui_sidebar_heading("Active Monitor", monitors ? "PG32UCDM" : NULL);
    ui_nav_item("picture", ICON_SUN, "Picture", str_eq(page, "picture"));
    ui_sidebar_line();
    ui_sidebar_heading("App", NULL);
    for (size_t i = 0; i < COUNT(nav); i++)
        ui_nav_item(nav[i].id, nav[i].icon, nav[i].label, str_eq(page, nav[i].id));
    ui_end();
    ui_content();
}
static void window_end(void) {
    ui_end();
    ui_end();
}

// ---- pages

static void settings_page(void) {
    window_begin("settings", false);
    ui_page("settings", "Settings");
    ui_card("Appearance & Language");
    Option themes[THEME_COUNT], languages[LANGUAGE_COUNT];
    for (int i = 0; i < THEME_COUNT; i++)
        themes[i] = (Option){theme_id((Theme)i), theme_label((Theme)i)};
    for (int i = 0; i < LANGUAGE_COUNT; i++)
        languages[i] = (Option){language_id((Language)i), language_label((Language)i)};
    ui_segmented_row("app-theme", "App Theme",
                     hint("Auto matches ROG, ProArt, or Standard to the active monitor."), themes,
                     THEME_COUNT, "rose-pine", false);
    static const Option rendering[] = {
        {"grayscale", "Smooth"}, {"subpixel", "ClearType"}, {"auto", "System"}};
    ui_segmented_row(
        "text-rendering", "Text Rendering",
        hint("Smooth avoids color fringing on OLED and dark themes; ClearType uses LCD subpixels."),
        rendering, 3, "grayscale", false);
    ui_dropdown_row("language", "Language",
                    hint("UI display language across navigation and settings."), languages,
                    LANGUAGE_COUNT, "en", false, NULL);
    ui_switch_row("sync-osd", "Sync Monitor OSD Language",
                  hint("Updates the monitor's own OSD menu language when changing app language."),
                  false, false);
    ui_end();
    ui_card("Behavior & Power");
    ui_switch_row("autostart", "Launch at login",
                  hint("Starts AsusDisplay in the system tray when you sign in."), false, false);
    ui_switch_row(
        "sync", "Sync brightness across monitors",
        hint("Adjusts all monitors together while keeping each monitor's brightness offset."),
        false, false);
    static const Option minutes[] = {
        {"0", "Off"}, {"5", "5m"}, {"10", "10m"}, {"15", "15m"}, {"30", "30m"}};
    ui_segmented_row(
        "idle", "Idle dimming (OLED)",
        hint("Dims screens when away without triggering display sleep, then restores on input."),
        minutes, COUNT(minutes), "0", false);
    ui_slider_row("idle-level", "Idle dim target brightness",
                  hint("Enable idle dimming above to adjust target brightness."), 10, 50, NULL,
                  true);
    ui_end();
    ui_end();
    window_end();
}

static void rows_page(void) {
    window_begin("picture", true);
    ui_page("picture", "Picture");
    ui_card("Rows");
    ui_slider_row("brightness", "Brightness", NO_HINT, 72, 100, NULL, false);
    ui_slider_row("contrast", "Contrast", hint_warning("Fixed while HDR is on."), 50, 100, "50%",
                  true);
    static const Option gamma[] = {{"1.8", "1.8"}, {"2.2", "2.2"}, {"2.4", "2.4"}};
    ui_segmented_row("gamma", "Gamma", hint_error("The monitor did not answer."), gamma, 3, "2.2",
                     false);
    ui_dropdown_row("preset", "Preset", NO_HINT, gamma, 3, NULL, false, "Choose a preset");
    ui_dropdown_row("preset-2", "Preset, disabled", NO_HINT, gamma, 3, "1.8", true, NULL);
    ui_row_badged("Black Equalizer", hint("Lifts dark areas."), "Unsaved", palette->gold);
    ui_hbox(6);
    ui_icon_button("undo", ICON_UNDO, false);
    ui_icon_button("undo-off", ICON_UNDO, true);
    ui_switch("equalizer", true, false);
    ui_switch("equalizer-off", true, true);
    ui_end();
    ui_end();
    ui_dim(true);
    ui_value_row("Firmware", hint("A dimmed row."), "MCM106", palette->subtle);
    ui_end();
    ui_row("Buttons", NO_HINT);
    ui_hbox(6);
    ui_button("normal", "Normal", BUTTON_NORMAL, false);
    ui_button("primary", "Primary", BUTTON_PRIMARY, false);
    ui_button("danger", "Danger", BUTTON_DANGER, false);
    ui_button("off", "Disabled", BUTTON_NORMAL, true);
    ui_end();
    ui_end();
    ui_end();
    ui_end();
    ui_footer();
    ui_banner(palette->gold, palette->border_control, "3 changed settings",
              "Applied live — keep as your new baseline or revert.");
    ui_button("revert", "Revert all", BUTTON_NORMAL, false);
    ui_button("keep", "Keep", BUTTON_PRIMARY, false);
    ui_end();
    ui_end();
    window_end();
    ui_toast("toast", "Brightness set to 72 on PG32UCDM.", false, "Undo", 84);
}

static void icon_card(void) {
    ui_card("Icons, badges and swatches");
    ui_card_item();
    ui_hbox_wrap(12);
    for (int icon = ICON_LOGO; icon < ICON_COUNT; icon++)
        ui_icon((Icon)icon, 20, palette->text);
    ui_end();
    ui_end();
    ui_card_item();
    ui_hbox(6);
    ui_badge("OLED", palette->accent);
    ui_badge("240 Hz", palette->foam);
    ui_badge("Warning", palette->gold);
    ui_badge("Lost", palette->love);
    ui_end();
    ui_hbox(8);
    static const Color colors[] = {0xffff0000, 0xffffa500, 0xffffff00, 0xff00ff00,
                                   0xff00ffff, 0xff0000ff, 0xffff00ff, 0xffffffff};
    for (size_t i = 0; i < COUNT(colors); i++)
        ui_swatch(ui_fmt("swatch-%zu", i), colors[i], i == 2);
    ui_end();
    ui_end();
    ui_end();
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
    ui_page("profiles", "Fields and texts");
    ui_message(
        "No monitors found",
        "Make sure DDC/CI is turned on in your monitor's menu (usually under System Setup), then rescan.");
    ui_message_button("message-rescan", "Rescan");
    ui_end();
    icon_card();
    ui_card("Fields");
    ui_card_item();
    ui_text_field("empty", &empty, "Profile name, e.g. Night", false);
    ui_text_field("filled", &filled, "", false);
    ui_button("save", "Save", BUTTON_PRIMARY, false);
    ui_end();
    ui_card_item();
    ui_text_field("long", &long_text, "", false);
    ui_text_field("disabled", &empty, "Not now", true);
    ui_end();
    ui_end();
    ui_card("Languages");
    for (int i = 0; i < LANGUAGE_COUNT; i += 2) {
        ui_value_row(language_label((Language)i), hint(tr((Language)i, TR_SETTINGS)),
                     language_id((Language)i), palette->subtle);
    }
    ui_end();
    ui_end();
    window_end();
    ui_toast(
        "toast",
        "The monitor stopped answering. This is a longer message that needs a second line to be told in full.",
        true, NULL, 0);
}

static void dialog_page(void) {
    rows_page();
    ui_dialog(
        "quit", 440, "Keep monitor changes?",
        "Changed on PG32UCDM (3). Your monitor already has these applied — keep them or revert before quitting?");
    ui_dialog_buttons();
    ui_button("cancel", "Cancel", BUTTON_NORMAL, false);
    ui_button("quit-revert", "Revert & Quit", BUTTON_DANGER, false);
    ui_button("quit-keep", "Keep & Quit", BUTTON_PRIMARY, false);
    ui_end();
    ui_end();
}

// The dropdown is the first thing on the page: there a press at one place finds it with the fonts
// of every system.
static void menu_page(void) {
    window_begin("settings", false);
    ui_page("menu", "Menu");
    ui_card("Language");
    Option languages[LANGUAGE_COUNT];
    for (int i = 0; i < LANGUAGE_COUNT; i++)
        languages[i] = (Option){language_id((Language)i), language_label((Language)i)};
    ui_dropdown_row("language", "Language", NO_HINT, languages, LANGUAGE_COUNT, "en", false, NULL);
    ui_end();
    ui_end();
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

// ---- running it

static size_t draw_until_idle(void (*page)(void)) {
    size_t painted = 0;
    for (int i = 0; i < 10 && ui_timeout() == 0; i++) {
        size_t count;
        ui_frame_begin(picture.width, picture.height, picture.scale);
        page();
        ui_frame_end(picture.pixels, picture.width, &count);
        painted += count;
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
    DesktopEvent e = {.kind = EV_MOUSE_DOWN,
                      .mouse = {.x = (int)((float)x * picture.scale),
                                .y = (int)((float)y * picture.scale),
                                .button = MOUSE_LEFT,
                                .clicks = 1}};
    ui_event(&e);
    e.kind = EV_MOUSE_UP;
    ui_event(&e);
}

int main(int argc, char **argv) {
    const char *folder = argc > 1 ? argv[1] : NULL;
    picture.scale = argc > 2 ? (float)atof(argv[2]) : 1;
    picture.width = (int)(POINTS_WIDE * picture.scale);
    picture.height = (int)(POINTS_HIGH * picture.scale);
    picture.pixels = malloc((size_t)picture.width * (size_t)picture.height * 4);
    Err err;
    if (!picture.pixels || !ui_start(&err)) {
        printf("cannot start: %s\n", picture.pixels ? err.msg : "out of memory");
        return 1;
    }
    text_set_subpixel(argc > 3);
    int failures = 0;
    for (int theme = 0; theme < THEME_COUNT; theme++) {
        theme_apply((Theme)theme, LINE_UNKNOWN);
        for (size_t i = 0; i < COUNT(pages); i++) {
            ui_repaint();
            size_t painted = draw_until_idle(pages[i].draw);
            if (pages[i].menu) {
                press(900, 178);
                painted = draw_until_idle(pages[i].draw);
            }
            failures += !painted;
            if (!painted) printf("%s: nothing was drawn\n", pages[i].name);
            char path[1024];
            snprintf(path, sizeof path, "%s/%s-%s.ppm", folder ? folder : "",
                     theme_id((Theme)theme), pages[i].name);
            if (folder && !save(path)) failures++;
        }
    }
    ui_stop();
    free(picture.pixels);
    return failures != 0;
}
