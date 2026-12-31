// asusdisplay-gui: options, the window and the main loop.
#include "base/console.h"
#include "base/environment.h"
#include "base/error.h"
#include "base/number.h"
#include "base/text.h"
#include "base/utf16.h"
#include "app/pages/pages.h"
#include "app/tray_menu.h"
#include "desktop/tray.h"
#include "service/worker.h"
#include "version.h"
#include "ui/run.h"
#ifdef _WIN32
#include <windows.h>
#undef MOD_ALT
#undef MOD_SHIFT
#endif

static const char HELP[] =
    "AsusDisplay " ASUSDISPLAY_VERSION "\n\n"
    "Usage: asusdisplay-gui [OPTIONS]\n\n"
    "Options:\n"
    "  --tray, --minimized     Start hidden in the system tray\n"
    "  -m, --monitor <INDEX>   Open on a specific monitor tab (0-based)\n"
    "  -p, --page <PAGE>       Open on a specific page (picture, color, gaming, oled-care, spatial, inputs, hotkeys, system, lightbar, proart, "
    "zenscreen, profiles, settings)\n"
    "  --all-vcp               Also show unsupported settings\n"
    "  -V, --version           Print version\n"
    "  -h, --help              Print help\n";

static App app;
static Ui *ui;
static Window *window; // NULL while the app is only in the tray

// ---- options

typedef struct {
    const char *const *words;
    int count;
} Arguments;

static bool has_option(Arguments a, const char *name) {
    for (int i = 1; i < a.count; i++)
        if (str_eq(a.words[i], name)) return true;
    return false;
}
static const char *option_value(Arguments a, const char *brief, const char *name) {
    for (int i = 1; i + 1 < a.count; i++)
        if (str_eq(a.words[i], brief) || str_eq(a.words[i], name)) return a.words[i + 1];
    return NULL;
}

static AppOptions read_options(Arguments a) {
    const char *monitor = option_value(a, "-m", "--monitor");
    i64 number;
    return (AppOptions){
        .hidden = has_option(a, "--tray") || has_option(a, "--minimized")
                  || has_option(a, "--background"),
        .all_vcp = has_option(a, "--all-vcp"),
        .monitor = monitor && parse_number(monitor, &number) && number >= 0 && number < INT32_MAX
                       ? (int)number
                       : -1,
        .page = option_value(a, "-p", "--page"),
    };
}

static int print(const char *text) {
#ifdef _WIN32
    AttachConsole(ATTACH_PARENT_PROCESS); // a program with windows has no console of its own
#endif
    out_puts(text);
    return out_flush() ? 0 : 1;
}

static void show_failure(const char *text) {
    err_fmt("asusdisplay-gui: %s\n", text);
#ifdef _WIN32
    Arena t = {0};
    MessageBoxW(NULL, utf16(&t, text), L"AsusDisplay",
                MB_ICONERROR); // nobody sees what a program with windows prints
    arena_release(&t);
#endif
}

// ---- the window

static bool show_window(void) {
    enum { ICON_SIZE = 128 };
    static const WindowOptions options = {
        .title = "AsusDisplay", .width = 1060, .height = 740, .min_width = 820, .min_height = 540};
    Err err = {0};
    if (window) {
        window_show(window);
        return true;
    }
    window = window_open(&options, &err);
    if (!window) {
        fail_context(&err, "failed to open window");
        show_failure(err.msg);
        return false;
    }
    Arena t = {0};
    window_set_icon(window, app_icon(&t, ICON_SIZE), ICON_SIZE, ICON_SIZE);
    arena_release(&t);
    ui_repaint(ui);
    app_window_shown(&app, true);
    return true;
}

// The app goes on in the tray.
static void close_window(void) {
    if (!window) return;
    window_close(window);
    window = NULL;
    app_window_shown(&app, false);
}

static void toggle_window(void) {
    if (window)
        close_window();
    else
        show_window();
}

static void obey_title_bar(void) {
    WindowAsk ask = ui_window_ask(ui);
    switch (ask.kind) {
    case ASK_NOTHING: break;
    case ASK_MOVE: window_start_move(window); break;
    case ASK_RESIZE: window_start_resize(window, ask.edge); break;
    case ASK_MINIMIZE: window_minimize(window); break;
    case ASK_MAXIMIZE: window_toggle_maximize(window); break;
    case ASK_CLOSE: close_window(); break;
    }
}

static void draw_window(void) {
    int width, height, stride;
    window_size(window, &width, &height);
    u32 *pixels = window_pixels(window, &stride);
    if (!pixels) return;
    ui_set_palette(ui, app.palette);
    ui_frame_begin(ui, width, height, window_scale(window));
    draw_app(ui, &app, window_state(window).maximized);
    RectList changed = ui_frame_end(ui, pixels, stride);
    if (changed.count) window_present(window, changed.at, changed.count);
    window_set_cursor(window, ui_cursor(ui));
    window_set_maximize_button(window, ui_maximize_button(ui));
    obey_title_bar();
}

// ---- the main loop

static void handle(const DesktopEvent *e) {
    switch (e->kind) {
    case EV_CLOSE: close_window(); break;
    case EV_HOTKEY: app_hotkey(&app, e->shortcut); break;
    case EV_DISPLAYS:
    case EV_RESUME: app_displays_changed(&app); break;
    case EV_TRAY_SCROLL: tray_scrolled(&app, e->tray_steps); break;
    case EV_DIALOG: files_chosen(&app); break;
    case EV_TRAY_CLICK: toggle_window(); break;
    case EV_TRAY_MENU:
        if (tray_menu_chosen(&app, e->tray_item) == TRAY_TOGGLE_WINDOW) toggle_window();
        break;
    case EV_QUIT: app.quit = true; break;   // the session ends: no time for questions
    case EV_THEME: app.dirty = true; break; // the smoothing of text may have changed too
    default:
        if (window) ui_event(ui, e);
    }
}

static int time_to_wait(void) {
    if (app.dirty || app.tray_changed || app.show_window) return 0;
    if (window && ui_needs_frame(ui)) return 0;
    return app_next_timeout(&app);
}

// Chinese and Japanese write many characters in shapes of their own.
static HanStyle han_style(Language language) {
    switch (language) {
    case LANGUAGE_JA: return HAN_JAPANESE;
    case LANGUAGE_ZH_TW: return HAN_TRADITIONAL;
    case LANGUAGE_KO: return HAN_KOREAN;
    default: return HAN_SIMPLIFIED;
    }
}

static void follow_text_settings(void) {
    const Settings *settings = &app.settings;
    bool subpixel = settings->text_rendering == TEXT_SUBPIXEL;
    if (settings->text_rendering == TEXT_AUTO) subpixel = desktop_prefers_subpixel();
    ui_set_text_style(ui, han_style(settings->language), subpixel);
}

static void run(void) {
    DesktopEvent e;
    while (!app.quit && desktop_next_event(&e, time_to_wait())) {
        do
            handle(&e);
        while (e.kind != EV_NONE && !app.quit && desktop_next_event(&e, 0));
        app_update(&app);
        if (app.quit) return;
        if (app.show_window) {
            app.show_window = false;
            show_window();
        }
        if (app.tray_changed) {
            app.tray_changed = false;
            tray_update(&app);
        }
        if (app.dirty) {
            app.dirty = false;
            follow_text_settings();
            ui_refresh(ui);
        }
        if (window && ui_needs_frame(ui)) draw_window();
    }
}

int main(int argc, char **argv) {
    Arena arena = {0};
    Err err = {0};
    Arguments arguments = {.words = program_arguments(&arena, &argc, argv), .count = argc};
    if (has_option(arguments, "-h") || has_option(arguments, "--help")) return print(HELP);
    if (has_option(arguments, "-V") || has_option(arguments, "--version"))
        return print("asusdisplay-gui " ASUSDISPLAY_VERSION "\n");
    AppOptions options = read_options(arguments);
#ifdef _WIN32
    AllowSetForegroundWindow(
        ASFW_ANY); // a new program may come to the front, and here lets the first one do so
#endif
    if (daemon_activate_existing(options.monitor, options.page, !options.hidden)) return 0;

    ui = desktop_start("asusdisplay", &err) ? ui_new(&err) : NULL;
    if (!ui) {
        show_failure(err.msg);
        return 1;
    }
    app_start(&app, &options);
    bool started = options.hidden || show_window();
    if (started) run();
    app_stop(&app);
    tray_release();
    if (window) window_close(window);
    ui_free(ui);
    desktop_stop();
    arena_release(&arena);
    return started ? 0 : 1;
}
