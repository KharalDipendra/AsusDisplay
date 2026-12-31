// What surrounds the pages: title bar, sidebar, footer, and what lies above everything else.
//
// The window is made of these parts, in this order:
//
//     ui_title_bar(ui, "AsusDisplay", maximized);
//     ... ui_monitor_tab() for each monitor
//     ui_title_bar_right(ui);
//     ... ui_toolbar_button()
//     ui_end(ui);
//     ui_window_body(ui);
//         ui_sidebar(ui);  ... ui_nav_item(), ui_sidebar_heading(), ui_sidebar_line()  ui_end(ui);
//         ui_content(ui);
//             ui_page(ui, id, title);  ... cards  ui_end(ui);
//             ui_footer(ui);  ... one ui_banner()  ui_end(ui);
//         ui_end(ui);
//     ui_end(ui);
//     ... ui_toast(), ui_dialog()
#pragma once
#include "ui.h"
#include "base/types.h"

// ---- title bar

// Opens the bar, ready for the tabs on the left. Where nothing is on it, it moves the window.
void ui_title_bar(Ui *ui, const char *title, bool maximized);
bool ui_monitor_tab(Ui *ui, const char *id, const char *name, const char *note, Color dot,
                    bool active);
// Goes on with the buttons on the right.
void ui_title_bar_right(Ui *ui);
bool ui_toolbar_button(Ui *ui, const char *id, Icon icon, const char *label);

// ---- below it

// Opens: sidebar and content, side by side.
void ui_window_body(Ui *ui);

// Opens.
void ui_sidebar(Ui *ui);
bool ui_nav_item(Ui *ui, const char *id, Icon icon, const char *label, bool active);
// `name` may be NULL.
void ui_sidebar_heading(Ui *ui, const char *title, const char *name);
void ui_sidebar_line(Ui *ui);

// Opens: a page and perhaps a footer.
void ui_content(Ui *ui);
// Opens a page that scrolls. Each id has a scroll position of its own. The title may be NULL.
void ui_page(Ui *ui, const char *id, const char *title);

#define FOOTER_HEIGHT 84.0f
// Opens.
void ui_footer(Ui *ui);
// Opens a bar with a dot and two lines of text, ready for the buttons on its right.
void ui_banner(Ui *ui, Color dot, Color border, const char *title, const char *text);

// Opens a card with a message instead of settings.
void ui_message(Ui *ui, const char *title, const char *text);
bool ui_message_button(Ui *ui, const char *id, const char *label);

// ---- above everything else, wherever in the code they stand

// A message in the corner, `lift` points above the bottom. Returns true when its button was
// pressed. An action of NULL is no button.
bool ui_toast(Ui *ui, const char *id, const char *text, bool error, const char *action, float lift);

// Opens a dialog. Returns true when the person wants to leave it: Escape, or a click beside it.
bool ui_dialog(Ui *ui, const char *id, float width, const char *title, const char *text);
// Opens the row of buttons at its end.
void ui_dialog_buttons(Ui *ui);

// ---- the keyboard

// The open dropdown, if any.
void ui_close_menu(Ui *ui);
// True when this KeyCode was pressed with these MOD_ keys and no control has used it.
bool ui_key(Ui *ui, u8 mods, int key);
