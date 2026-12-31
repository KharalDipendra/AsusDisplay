// asusdisplay-gui: the window and the main loop.
#include "base/environment.h"
#include "options.h"
#include "pages/pages.h"
#include "service/server.h"
#include "startup.h"
#include "tray_menu.h"
#include "ui/run.h"
#include "version.h"

typedef struct {
    App app;
    Drafts drafts;
    TrayMenu tray;
    Ui *ui;
} Gui;

// ---- the window

static bool open_window(Gui *g) {
    enum { ICON_SIZE = 128 };
    static const WindowOptions OPTIONS = {
        .title = "AsusDisplay", .width = 1060, .height = 740, .min_width = 820, .min_height = 540};
    Err err = {0};
    if (g->app.window_is_open) {
        window_show();
        return true;
    }
    if (!window_open(&OPTIONS, &err)) {
        fail_context(&err, "failed to open window");
        startup_show_failure(err.msg);
        return false;
    }
    Arena t = {0};
    window_set_icon(app_icon(&t, ICON_SIZE), ICON_SIZE, ICON_SIZE);
    arena_release(&t);
    ui_repaint(g->ui);
    app_window_shown(&g->app, true);
    return true;
}

// The app goes on in the tray. Without one, a window that is gone could not be brought back: it is
// minimized instead, and the preferences have a button to quit.
static void close_window(Gui *g) {
    if (!g->app.window_is_open) return;
    if (!tray_is_shown()) {
        window_minimize();
        return;
    }
    window_close();
    app_window_shown(&g->app, false);
}

static void toggle_window(Gui *g) {
    if (g->app.window_is_open)
        close_window(g);
    else
        open_window(g);
}

static void obey_title_bar(Gui *g) {
    WindowAsk ask = ui_window_ask(g->ui);
    switch (ask.kind) {
    case ASK_NOTHING: break;
    case ASK_MOVE: window_start_move(); break;
    case ASK_RESIZE: window_start_resize(ask.edge); break;
    case ASK_MINIMIZE: window_minimize(); break;
    case ASK_MAXIMIZE: window_toggle_maximize(); break;
    case ASK_CLOSE: close_window(g); break;
    }
}

static void draw_window(Gui *g) {
    int width, height, stride;
    window_size(&width, &height);
    u32 *pixels = window_pixels(&stride);
    if (!pixels) return;
    ui_frame_begin(g->ui, width, height, window_scale());
    draw_app(g->ui, &g->app, &g->drafts, window_is_maximized());
    RectList changed = ui_frame_end(g->ui, pixels, stride);
    if (changed.count) window_present(changed.at, changed.count);
    window_set_cursor(ui_cursor(g->ui));
    window_set_maximize_button(ui_maximize_button(g->ui));
    obey_title_bar(g);
}

// ---- what changes the look

// Chinese and Japanese write many characters in shapes of their own.
static HanStyle han_style(Language language) {
    switch (language) {
    case LANGUAGE_JA: return HAN_JAPANESE;
    case LANGUAGE_ZH_TW: return HAN_TRADITIONAL;
    case LANGUAGE_KO: return HAN_KOREAN;
    default: return HAN_SIMPLIFIED;
    }
}

static bool wants_subpixels(TextRendering rendering) {
    return rendering == TEXT_AUTO ? desktop_prefers_subpixel() : rendering == TEXT_SUBPIXEL;
}

static void show_changes(Gui *g) {
    const Preferences *p = &g->app.preferences;
    ui_set_palette(g->ui, g->app.palette);
    ui_set_text_style(g->ui, han_style(p->language), wants_subpixels(p->text_rendering));
    ui_refresh(g->ui);
    tray_menu_update(&g->tray, &g->app);
}

// ---- the main loop

static void handle(Gui *g, const DesktopEvent *e) {
    App *a = &g->app;
    switch (e->kind) {
    case EV_CLOSE: close_window(g); break;
    case EV_SHORTCUT: shortcut_keys_pressed(&a->shortcuts, e->shortcut, a->monitors.active); break;
    case EV_DISPLAYS:
    case EV_RESUME: request_send((Request){.kind = REQUEST_CHECK_DISPLAYS}); break;
    case EV_TRAY_CLICK: toggle_window(g); break;
    case EV_TRAY_MENU:
        if (tray_menu_chosen(a, e->tray_item)) toggle_window(g);
        break;
    case EV_TRAY_SCROLL: tray_menu_scrolled(a, e->tray_steps); break;
    case EV_DIALOG: file_errand_finish(&g->drafts.errand, a); break;
    // The session ends: no time for questions.
    case EV_QUIT: a->quit = true; break;
    // The smoothing of text may have changed too.
    case EV_THEME: a->redraw = true; break;
    default:
        if (g->app.window_is_open) ui_event(g->ui, e);
    }
}

static int time_to_wait(const Gui *g) {
    if (g->app.redraw || g->app.show_window) return 0;
    if (g->app.window_is_open && ui_needs_frame(g->ui)) return 0;
    return app_next_timeout(&g->app);
}

static void run(Gui *g) {
    App *a = &g->app;
    DesktopEvent e;
    while (!a->quit && desktop_next_event(&e, time_to_wait(g))) {
        do
            handle(g, &e);
        while (e.kind != EV_NONE && !a->quit && desktop_next_event(&e, 0));
        app_update(a);
        if (a->quit) return;
        if (a->show_window) {
            a->show_window = false;
            open_window(g);
        }
        if (a->redraw) {
            a->redraw = false;
            show_changes(g);
        }
        if (g->app.window_is_open && ui_needs_frame(g->ui)) draw_window(g);
    }
}

// ---- start and end

static bool start_and_run(Gui *g, const AppOptions *options) {
    Err err = {0};
    g->ui = desktop_start("asusdisplay", &err) ? ui_new(&err) : NULL;
    if (!g->ui) {
        startup_show_failure(err.msg);
        return false;
    }
    app_start(&g->app, options);
    bool started = options->hidden || open_window(g);
    if (started) run(g);
    app_stop(&g->app);
    tray_menu_release(&g->tray);
    window_close();
    ui_free(g->ui);
    desktop_stop();
    return started;
}

int main(int argc, char **argv) {
    Arena arena = {0};
    const char *const *words = program_arguments(&arena, &argc, argv);
    const StartOptions options = options_read(words, argc);
    switch (options.kind) {
    case START_FOR_HELP: return startup_print(OPTIONS_HELP) ? 0 : 1;
    case START_FOR_VERSION:
        return startup_print("asusdisplay-gui " ASUSDISPLAY_VERSION "\n") ? 0 : 1;
    case START_APP: break;
    }
    startup_let_other_come_forward();
    if (server_show_running(options.app.monitor, options.app.page, !options.app.hidden)) return 0;
    Gui gui = {.drafts = DRAFTS_AT_START};
    bool started = start_and_run(&gui, &options.app);
    arena_release(&arena);
    return started ? 0 : 1;
}
