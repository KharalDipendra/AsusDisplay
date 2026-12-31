// The window's contents. Every function here describes what is on screen right now with the widgets of ui.h, from top to bottom.
// What the app knows comes from `App`; what a person does goes back through the functions of app.h.
//
// One rule for lists: an app_*() call may replace the list it is about, so remember what was pressed and call it after the loop.
#pragma once
#include "app.h"
#include "ui.h"

// shell.c: title bar, navigation, the current page, footer, toast and questions.
void draw_app(App *a, bool maximized);

// The cards of each page.
void feature_page_cards(App *a, Page page);                 // page_monitor.c: Picture, Color, Gaming, OLED, Spatial, Inputs, System
void proart_page(App *a);
void zenscreen_page(App *a);
void profiles_page(App *a);                                 // page_profiles.c, with the schedule and the rules for apps
void hotkeys_page(App *a);
void lightbar_page(App *a);
void settings_page(App *a);

// A file dialog holds up the program until it is closed, so a page only asks for one. It opens once the frame is on screen.
typedef enum {
    FILES_NONE, FILES_FIRMWARE_FOLDER, FILES_EXPORT_PROFILE, FILES_EXPORT_DISPLAYWIDGET, FILES_IMPORT_PROFILE, FILES_SAVE_REPORT, FILES_INSTALL_ICC,
} FileTask;
void files_ask(FileTask task, const char *subject);         // subject: the profile's name, or the file name to suggest. May be NULL
bool files_asked(void);
void files_run(App *a, Window *w);

// Small things that several pages use.
bool feature_usable(const FeatureState *f);                 // there is one, and nothing stops it from being changed
bool update_installs_itself(const UpdateInfo *u);           // no: the person has to download it
