// The window's contents. A page is a function that runs for every frame: it reads the views of the
// app, says with the widgets of ui/ui.h what is on screen, and calls a function of app.h or of one
// view when a person has used a control. It keeps nothing, sends no request itself and changes no
// view in place: of the preferences and the like it changes a copy and hands that over.
//
// One rule for lists: such a call may replace the list it is about. So remember what was pressed,
// and make the call after the loop.
#pragma once
#include "app/app.h"
#include "drafts.h"
#include "ui/shell.h"

// Everything in the window, for one frame (frame.c).
void draw_app(Ui *ui, App *a, Drafts *drafts, bool maximized);
// The message and the questions over it (dialogs.c). `above_footer`: the message is not to hide it.
void draw_dialogs(Ui *ui, App *a, bool above_footer);

// ---- the cards of each page. Those of a monitor are drawn only when its settings were read

void picture_page(Ui *ui, App *a);
void oled_page(Ui *ui, App *a);
void system_page(Ui *ui, App *a, FileErrand *errand);
// Color, Gaming, Spatial and Inputs: nothing but settings (setting_rows.c).
void plain_page(Ui *ui, App *a, Page page);

void proart_page(Ui *ui, const App *a, FileErrand *errand);
void zenscreen_page(Ui *ui, App *a);
void profiles_page(Ui *ui, App *a, Drafts *drafts);
void shortcuts_page(Ui *ui, App *a);
void lightbar_page(Ui *ui, LightbarView *v, LightbarDraft *draft);
void preferences_page(Ui *ui, App *a);

// ---- cards with a file of their own

void schedule_card(Ui *ui, App *a, EntryDraft *draft);
void program_rules_card(Ui *ui, App *a, RuleDraft *draft);
void lightbar_rules_card(Ui *ui, LightbarView *v, LightbarDraft *draft);

// About a new version of this program: above every page, and among the preferences (new_version.c).
void new_version_banner(Ui *ui, UpdateView *v);
void new_version_row(Ui *ui, UpdateView *v);
