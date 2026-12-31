// Running the widgets: for the main loop, and for tests that draw without a window.
//
//     while (desktop_next_event(&event, ui_needs_frame(ui) ? 0 : -1)) {
//         ui_event(ui, &event);
//         if (event.kind != EV_NONE || !ui_needs_frame(ui)) continue;
//         ui_frame_begin(ui, width, height, scale);
//         draw_the_app(ui);
//         RectList changed = ui_frame_end(ui, pixels, stride);
//         if (changed.count) window_present(window, changed.at, changed.count);
//         window_set_cursor(window, ui_cursor(ui));
//         window_set_maximize_button(window, ui_maximize_button(ui));
//         obey(window, ui_window_ask(ui));
//     }
#pragma once
#include "base/error.h"
#include "desktop/window.h"
#include "ui.h"

// Finds the fonts; NULL when there are none.
Ui *ui_new(Err *err);
void ui_free(Ui *ui);

// ---- before a frame

// Ignores what it has no use for.
void ui_event(Ui *ui, const DesktopEvent *event);
bool ui_needs_frame(const Ui *ui);
// What the pages show has changed: asks for a frame.
void ui_refresh(Ui *ui);
// The picture was lost: asks for a frame that paints all of it.
void ui_repaint(Ui *ui);

// These take effect with the next frame. Call ui_refresh() after a change.
void ui_set_palette(Ui *ui, PaletteName name);
void ui_set_text_style(Ui *ui, HanStyle han, bool subpixel);

// ---- a frame

// Pixels.
void ui_frame_begin(Ui *ui, int width, int height, float scale);
// Paints into `pixels`, which have to hold the last frame still. Returns the areas that changed:
// none when nothing looks different, or when another frame has to be drawn at once.
RectList ui_frame_end(Ui *ui, u32 *pixels, int stride);

// ---- after it

Cursor ui_cursor(const Ui *ui);
// Where the title bar shows it.
Rect ui_maximize_button(const Ui *ui);

// What the title bar and the window's edges were used for. Asking takes it back.
typedef enum { ASK_NOTHING, ASK_MOVE, ASK_RESIZE, ASK_MINIMIZE, ASK_MAXIMIZE, ASK_CLOSE } AskKind;
typedef struct {
    AskKind kind;
    // ASK_RESIZE.
    Edge edge;
} WindowAsk;
WindowAsk ui_window_ask(Ui *ui);
