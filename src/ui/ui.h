// The app's widgets, for whoever writes a page.
//
// A page is a function that runs from top to bottom whenever something has happened. It says what
// to show, and each control answers at once whether the person has just used it. No widget has to
// be created, updated or removed. The values belong to the page: a control gets a pointer to one,
// shows it, and changes it when the person does.
//
//     static void behaviour_page(Ui *ui, Behaviour *b) {
//         static const Option minutes[] = {{0, "Off"}, {5, "5m"}, {10, "10m"}};
//
//         ui_card(ui, "Behavior & Power");
//         if (ui_switch_row(ui, "autostart", "Launch at login", NO_HINT, &b->autostart, false))
//             autostart_set(b->autostart);
//         ui_segmented_row(ui, "idle", "Idle dimming", hint("Dims screens while you are away."),
//                          OPTIONS(minutes), &b->idle_minutes, false);
//         ui_slider_row(ui, "level", "Brightness while idle", NO_HINT, &b->idle_level, 50, NULL,
//                       b->idle_minutes == 0);
//
//         ui_row(ui, "Saved behaviour", hint("Goes back to how it was at the start."));
//         ui_hbox(ui, 6);
//         if (ui_button(ui, "keep", "Keep", BUTTON_PRIMARY, false)) behaviour_keep(b);
//         if (ui_button(ui, "revert", "Revert", BUTTON_DANGER, false)) behaviour_revert(b);
//         ui_end(ui); // the box around the buttons
//         ui_end(ui); // the row
//         ui_end(ui); // the card
//     }
//
// Rules
//   * What is marked "opens" below stays open until its ui_end(). What comes in between is inside.
//   * An id is any text that no other control on screen has. For a list see ui_push_index().
//   * Texts are copied, so they may be temporary: see ui_fmt().
//   * `disabled` draws the control faded and out of reach.
//   * Sizes are in points. theme.h has the usual ones.
//
// The other headers: run.h for the main loop, shell.h for what surrounds the pages, box.h to make a
// widget that is not here.
#pragma once
#include "base/arena.h"
#include "draw/icons.h"
#include "draw/text.h"
#include "theme.h"

typedef struct Ui Ui;

// The palette in use.
const Palette *ui_colors(const Ui *ui);

// ---- cards and rows

// The small text below a label.
typedef enum { HINT_PLAIN, HINT_WARNING, HINT_ERROR } HintTone;
typedef struct {
    // NULL: none.
    const char *text;
    HintTone tone;
} Hint;
#define NO_HINT ((Hint){NULL, HINT_PLAIN})
Hint hint(const char *text);
Hint hint_warning(const char *text);
Hint hint_error(const char *text);

// Opens a card that holds rows. The title may be NULL.
void ui_card(Ui *ui, const char *title);
// Opens a row: label and hint on the left, and room on the right for one control or a box of them.
void ui_row(Ui *ui, const char *label, Hint hint);
// The same with a badge behind the label. A badge of NULL is none.
void ui_row_badged(Ui *ui, const char *label, Hint hint, const char *badge, Color badge_color);
// Opens a row with nothing on it yet.
void ui_card_item(Ui *ui);
void ui_section_header(Ui *ui, const char *title);

// ---- controls

// All of them return true when the person has just used them. Those with a value have changed it by
// then. Choosing what is chosen already counts too.

typedef enum { BUTTON_NORMAL, BUTTON_PRIMARY, BUTTON_DANGER } ButtonKind;
bool ui_button(Ui *ui, const char *id, const char *label, ButtonKind kind, bool disabled);
bool ui_icon_button(Ui *ui, const char *id, Icon icon, bool disabled);
bool ui_switch(Ui *ui, const char *id, bool *on, bool disabled);
bool ui_swatch(Ui *ui, const char *id, Color color, bool active);

// From 0 to `max`, by mouse, wheel and arrow keys. `readout` is shown instead of the number unless
// it is NULL.
bool ui_slider(Ui *ui, const char *id, int *value, int max, const char *readout, bool disabled);

// A choice from a few options, side by side, or from many, in a menu. A value that no option has,
// such as -1, means that none is chosen. A dropdown then shows `placeholder`, or "Select…".
typedef struct {
    int value;
    const char *label;
} Option;
typedef struct {
    const Option *at;
    size_t count;
} Options;
#define OPTIONS(array) ((Options){(array), COUNT(array)})
bool ui_segmented(Ui *ui, const char *id, Options options, int *value, bool disabled);
bool ui_dropdown(Ui *ui, const char *id, Options options, int *value, const char *placeholder,
                 bool disabled);
// The same with a width other than DROPDOWN_WIDTH.
bool ui_dropdown_sized(Ui *ui, const char *id, float width, Options options, int *value,
                       const char *placeholder, bool disabled);

// A line of text to edit. It takes all the room there is. Returns true when Enter was pressed.
typedef struct {
    char text[256];
    // Bytes; the selection is between them.
    int cursor, anchor;
    // Pixels cut off on the left.
    float scroll;
} TextField;
bool ui_text_field(Ui *ui, const char *id, TextField *field, const char *placeholder,
                   bool disabled);
void text_field_set(TextField *field, const char *text);
// Gives a control the keyboard, for example a field after its text was used.
void ui_focus(Ui *ui, const char *id);

// ---- a row with one control on it, in one call

bool ui_button_row(Ui *ui, const char *id, const char *label, Hint hint, const char *button,
                   ButtonKind kind, bool disabled);
bool ui_switch_row(Ui *ui, const char *id, const char *label, Hint hint, bool *on, bool disabled);
bool ui_slider_row(Ui *ui, const char *id, const char *label, Hint hint, int *value, int max,
                   const char *readout, bool disabled);
bool ui_segmented_row(Ui *ui, const char *id, const char *label, Hint hint, Options options,
                      int *value, bool disabled);
bool ui_dropdown_row(Ui *ui, const char *id, const char *label, Hint hint, Options options,
                     int *value, const char *placeholder, bool disabled);
void ui_value_row(Ui *ui, const char *label, Hint hint, const char *value, Color color);

// ---- things to look at

// The first continues on a new line where it has to, the second ends with an ellipsis instead.
void ui_text(Ui *ui, const char *text, float size, Weight weight, Color color);
void ui_text_line(Ui *ui, const char *text, float size, Weight weight, Color color);
void ui_icon(Ui *ui, Icon icon, float size, Color color);
void ui_dot(Ui *ui, float size, Color color);
void ui_badge(Ui *ui, const char *label, Color color);

// ---- putting several things together

// Each opens a box, except ui_space().

// Side by side, as wide as its content.
void ui_hbox(Ui *ui, float gap);
// Side by side, as wide as the row allows: for a text field.
void ui_hbox_fill(Ui *ui, float gap);
// Side by side, and on several lines when there is no room.
void ui_hbox_wrap(Ui *ui, float gap);
// One below the other, centred.
void ui_vbox(Ui *ui, float gap);
// Keeps its size, whether something is in it or not.
void ui_slot(Ui *ui, float width, float height);
// Draws what is inside faded. It can go around rows too.
void ui_dim(Ui *ui, bool dimmed);
void ui_space(Ui *ui, float width, float height);

// Closes what was opened last.
void ui_end(Ui *ui);

// Until ui_pop_index(), ids count as different for every index: for the controls of a list's lines.
void ui_push_index(Ui *ui, int index);
void ui_pop_index(Ui *ui);

// Memory that lasts for this frame, and printf into it.
Arena *ui_arena(Ui *ui);
const char *ui_fmt(Ui *ui, const char *format, ...) PRINTF(2, 3);
