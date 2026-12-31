// The app's widgets. Nothing is kept between frames for a page to manage: whenever something happens, the page's code runs from
// the top, describes what it wants to show, and each widget returns what the person just did to it. The page owns the values.
//
// How a page is written:
//
//     static void behaviour_page(Settings *s) {
//         ui_card("Behavior & Power");
//
//         // A row is a label and a hint on the left and a control on the right. The common ones are one call.
//         if (ui_switch_row("autostart", "Launch at login", hint("Starts in the system tray when you sign in."), s->autostart, false))
//             set_autostart(!s->autostart);
//
//         static const Option minutes[] = {{"0", "Off"}, {"5", "5m"}, {"10", "10m"}};
//         int pick = ui_segmented_row("idle", "Idle dimming", NO_HINT, minutes, COUNT(minutes), ui_fmt("%d", s->idle_minutes), false);
//         if (pick >= 0) s->idle_minutes = atoi(minutes[pick].value);
//
//         int level = ui_slider_row("idle-level", "Brightness while idle", NO_HINT, s->level, 50, NULL, !s->idle_minutes);
//         if (level >= 0) s->level = level;
//
//         // Anything else goes between ui_row() and ui_end().
//         for (int i = 0; i < s->profile_count; i++) {
//             ui_push_index(i);                             // so that the buttons of each row have ids of their own
//             ui_row(s->profiles[i].name, NO_HINT);
//             ui_hbox(6);
//             if (ui_button("apply", "Apply", BUTTON_PRIMARY, false)) apply_profile(i);
//             if (ui_button("delete", "Delete", BUTTON_DANGER, false)) delete_profile(i);
//             ui_end();
//             ui_end();
//             ui_pop_index();
//         }
//         ui_end();                                         // the card
//     }
//
// Rules
//   * Everything that says "open" below stays open until its ui_end(). Widgets inside it are placed one after the other.
//   * Ids are plain text and only have to differ among the widgets that are visible together. Texts are copied, so they may be temporary.
//   * Widgets with several answers return -1 when nothing happened.
//   * Sizes are in points. See theme.h for the usual ones.
//
// The main loop:
//
//     while (desktop_next_event(&ev, ui_timeout())) {
//         do { handle_window_events(&ev); ui_event(&ev); } while (desktop_next_event(&ev, 0) && ev.kind != EV_NONE);
//         if (ui_timeout() != 0) continue;                  // nothing to draw
//         ui_frame_begin(width, height, scale);
//         draw_the_app();
//         changed = ui_frame_end(pixels, stride, &count);
//         if (count) window_present(window, changed, count);
//         window_set_cursor(window, ui_cursor());
//         window_set_maximize_button(window, ui_maximize_button());
//         obey(ui_window_ask(&edge));                       // minimize, maximize, move, resize or close
//     }
//
// text_set_language(), text_set_subpixel() and theme_apply() take effect with the next frame; call ui_refresh() after them.
#pragma once
#include "draw/icons.h"
#include "draw/text.h"
#include "theme.h"
#include "desktop/window.h"

// ---------------------------------------------------------------- running it

bool ui_start(Err *err);                                    // finds the fonts
void ui_stop(void);
void ui_event(const Event *e);                              // every event from desktop_next_event(); ignores those it does not need
int ui_timeout(void);                                       // for desktop_next_event(): 0 = draw a frame now, -1 = nothing to draw
void ui_refresh(void);                                      // what the pages show has changed: draw a frame
void ui_repaint(void);                                      // the picture was lost (EV_PAINT, EV_RESIZE): paint all of it

void ui_frame_begin(int width, int height, float scale);    // pixels
const Rect *ui_frame_end(u32 *pixels, int stride, size_t *count);  // the changed parts; count 0: nothing to present

// What the title bar and the window's edges were used for in this frame.
typedef enum { ASK_NOTHING, ASK_MOVE, ASK_RESIZE, ASK_MINIMIZE, ASK_MAXIMIZE, ASK_CLOSE } WindowAsk;
WindowAsk ui_window_ask(Edge *edge);
Rect ui_maximize_button(void);                              // where it is, for window_set_maximize_button()
Cursor ui_cursor(void);

// ---------------------------------------------------------------- the window

// Title bar: ui_title_bar(), monitor tabs, ui_title_bar_right(), toolbar buttons, ui_end(). The space between them moves the window.
void ui_title_bar(const char *title, bool maximized);       // open
bool ui_monitor_tab(const char *id, const char *name, const char *note, Color dot, bool active);
void ui_title_bar_right(void);
bool ui_toolbar_button(const char *id, Icon icon, const char *label);

void ui_window_body(void);                                  // open: everything below the title bar, side by side
void ui_sidebar(void);                                      // open: the navigation on the left; scrolls
bool ui_nav_item(const char *id, Icon icon, const char *label, bool active);
void ui_sidebar_heading(const char *title, const char *name);  // name: a line below it, or NULL
void ui_sidebar_line(void);
void ui_content(void);                                      // open: the rest of the window; holds a ui_page() and perhaps a ui_footer()
void ui_page(const char *id, const char *title);            // open: scrolls; keeps one scroll position per id
#define FOOTER_HEIGHT 84.0f
void ui_footer(void);                                       // open: docked below the page, for one ui_banner()

// A bar with a dot, two lines of text and buttons on the right.
void ui_banner(Color dot, Color border, const char *title, const char *text);  // open: buttons
void ui_message(const char *title, const char *text);       // open: a card with a message instead of settings, perhaps with ...
bool ui_message_button(const char *id, const char *label);

// Drawn above everything else, so the place in the code does not matter.
// Toast: true when the action button was pressed. `action` may be NULL. `lift`: points above the bottom corner, e.g. FOOTER_HEIGHT.
bool ui_toast(const char *id, const char *text, bool error, const char *action, float lift);
bool ui_dialog(const char *id, float width, const char *title, const char *text);  // open. true: Escape or a click beside it
void ui_dialog_buttons(void);                               // open, inside ui_dialog(): a row of buttons on the right

// ---------------------------------------------------------------- cards and rows

typedef struct { const char *text; Color color; } Hint;     // small text below a label; text NULL: none
#define NO_HINT ((Hint){NULL, 0})
Hint hint(const char *text);
Hint hint_warning(const char *text);
Hint hint_error(const char *text);

void ui_card(const char *title);                            // open: rows. `title` may be NULL or "" for none
void ui_card_item(void);                                    // open: a row of your own, with the usual padding, items side by side
void ui_row(const char *label, Hint h);                     // open: one control, or a box of several
void ui_row_badged(const char *label, Hint h, const char *badge, Color badge_color);  // open. badge may be NULL
void ui_value_row(const char *label, Hint h, const char *value, Color color);

typedef struct { const char *value, *label; } Option;       // what the program calls it, what people read
typedef enum { BUTTON_NORMAL, BUTTON_PRIMARY, BUTTON_DANGER } ButtonKind;

bool ui_switch_row(const char *id, const char *label, Hint h, bool on, bool disabled);
bool ui_flip_row(const char *id, const char *label, Hint h, bool *on, bool disabled);  // changes *on itself. true: it did
bool ui_button_row(const char *id, const char *label, Hint h, const char *button, ButtonKind kind, bool disabled);
int ui_slider_row(const char *id, const char *label, Hint h, int value, int max, const char *readout, bool disabled);
int ui_segmented_row(const char *id, const char *label, Hint h, const Option *o, size_t count, const char *selected, bool disabled);
int ui_dropdown_row(const char *id, const char *label, Hint h, const Option *o, size_t count, const char *selected, bool disabled,
                    const char *placeholder);

// ---------------------------------------------------------------- controls

bool ui_button(const char *id, const char *label, ButtonKind kind, bool disabled);
bool ui_icon_button(const char *id, Icon icon, bool disabled);
bool ui_switch(const char *id, bool on, bool disabled);     // true: the person wants the other state
// Returns the new value while dragging, on a click, the wheel (Shift: steps of 5) and the arrow keys. `readout` replaces the number.
int ui_slider(const char *id, int value, int max, const char *readout, bool disabled);
// Both return the index of the chosen option. `selected` is a value, or NULL for none.
int ui_segmented(const char *id, const Option *o, size_t count, const char *selected, bool disabled);
int ui_dropdown(const char *id, const Option *o, size_t count, const char *selected, bool disabled, float width,
                const char *placeholder);
void ui_close_menu(void);                                   // the open dropdown, if any. Escape and changing the page do this too
bool ui_swatch(const char *id, Color color, bool active);

typedef struct {
    char text[256];
    int cursor, anchor;                                     // bytes; the selection is between them
    float scroll;                                           // pixels cut off on the left
} TextField;
bool ui_text_field(const char *id, TextField *f, const char *placeholder, bool disabled);  // true: Enter was pressed. Fills the row
void text_field_set(TextField *f, const char *text);
void ui_focus(const char *id);                              // the next frame gives this control the keyboard

void ui_badge(const char *label, Color color);
void ui_section_header(const char *title);
void ui_text(const char *s, float size, Weight weight, Color color);       // wraps where it has to
void ui_text_line(const char *s, float size, Weight weight, Color color);  // one line, ends with an ellipsis where it has to

// ---------------------------------------------------------------- building blocks

void ui_hbox(float gap);                                    // open: side by side, centred
void ui_hbox_fill(float gap);                               // open: the same, as wide as the row allows. For a text field with a button
void ui_hbox_wrap(float gap);                               // open: the same, on several lines when there is no room, aligned right
void ui_space(float width, float height);
void ui_dim(bool dimmed);                                   // open: everything inside at 45% opacity
void ui_end(void);                                          // closes whatever was opened last

const char *ui_fmt(const char *fmt, ...) PRINTF(1, 2);      // printf into memory that lasts for this frame
Arena *ui_arena(void);                                      // that memory
void ui_push_index(int index);                              // makes the ids until ui_pop_index() different for every index
void ui_pop_index(void);
bool ui_key(u8 mods, int key);                              // true when this key was pressed and no widget used it

// For widgets that are not here: describe a box, ask what the mouse and keyboard are doing to it, draw into it.
typedef enum { ACROSS, DOWN } Axis;
typedef enum { ALIGN_STRETCH, ALIGN_START, ALIGN_CENTER, ALIGN_END } Align;  // across the axis
typedef enum { PACK_START, PACK_CENTER, PACK_END, PACK_BETWEEN } Pack;       // along the axis
typedef enum { FLOAT_NONE, FLOAT_BELOW, FLOAT_BOTTOM_RIGHT, FLOAT_COVER } Floating;  // below its parent, in the window's corner, over all
typedef enum { SHADOW_NONE, SHADOW_SMALL, SHADOW_LARGE } Shadow;
typedef struct { float left, top, right, bottom; } Pad;
#define PAD(x, y) ((Pad){(x), (y), (x), (y)})
#define PAD_ALL(p) ((Pad){(p), (p), (p), (p)})

typedef struct {
    u32 id;                                                 // from ui_id(); 0: the mouse does not notice it
    Axis axis;
    float gap;
    Pad pad;
    Align align;
    Pack pack;
    bool wrap;                                              // continue on a new line when there is no room
    float width, height;                                    // 0: as large as the content
    float min_width, min_height, max_width, max_height;     // 0: no limit
    bool grow;                                              // takes an equal share of the free room
    bool rigid;                                             // keeps its size when there is not enough room
    bool center;                                            // in the middle of the free room across the parent's axis
    Color fill, border;
    float border_width, radius;
    Pad line;                                               // thin lines along single edges, as thick as given here
    Shadow shadow;
    float opacity;                                          // 0 counts as 1
    bool clip, scroll;                                      // cut off what does not fit; scroll it (needs an id)
    Floating floating;
    bool focusable;                                         // can be reached with Tab
    Cursor cursor;
} Box;

u32 ui_id(const char *name);
void ui_box(Box b);                                         // open

typedef struct {
    bool hovered;                                           // the mouse is over it (and not holding something else)
    bool held;                                              // the left button went down on it and is still down
    bool pressed;                                           // ... in this very frame
    bool clicked;                                           // released over it, or Enter or Space while it has the focus
    bool focused;                                           // has the keyboard
    bool focus_visible;                                     // ... and got it by keyboard, so it should show a ring
} Touch;
Touch ui_touch(u32 id);                                     // what happened to the box with this id, as it was drawn last time
void ui_icon(Icon icon, float size, Color color);
void ui_dot(float size, Color color);
