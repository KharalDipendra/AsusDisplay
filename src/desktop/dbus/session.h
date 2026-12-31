// The message buses, and what the person's desktop does for us over them. Everything that we
// remember about it is in here.
//
//   values.h, dbus.h     the protocol
//   session.c            opens both buses and finds out whom a message is for
//   appearance.c         light or dark
//   file_dialog.c, dialog_program.c    the file dialog, from the desktop or from a program
//   notify.c             notifications and opening links
//   tray.c, tray_menu.c, tray_properties.c    the tray icon
#pragma once
#include "base/process.h"
#include "base/thread.h"
#include "../desktop_linux.h"
#include "bus/dbus.h"
#include <stdatomic.h>

// ---- state

// The portal's own numbers.
typedef enum { SCHEME_ANY = 0, SCHEME_DARK = 1, SCHEME_LIGHT = 2 } ColorScheme;
typedef struct {
    ColorScheme scheme;
    // The call that asked for it.
    u32 question;
} Appearance;

typedef enum { DIALOG_CLOSED, PORTAL_ASKED, PORTAL_SHOWS_IT, PROGRAM_SHOWS_IT } DialogState;
typedef struct {
    DialogState state;
    // Of all texts in here. While a program shows the dialog, it belongs to that thread.
    Arena arena;
    DialogOptions wanted;
    // What was chosen.
    char *path;
    // Our question to the portal, the object that will send the answer, and how many we asked.
    u32 question;
    const char *request;
    u32 count;
    // The thread that waits for the program, whether it is done, and what the program printed.
    Thread program;
    atomic_bool program_ended;
    ProcResult printed;
} FileDialog;

typedef struct {
    u32 *pixels;
    int size;
} TrayIcon;
typedef struct {
    bool shown;
    // Of everything below.
    Arena arena;
    // The one that we were given and one half as large.
    TrayIcon icons[2];
    TrayText text;
    TrayItem *items;
    size_t count;
    // Counts the changes to the menu.
    u32 revision;
} Tray;

typedef struct {
    // The one of this login, and that of the whole computer, which knows when it goes to sleep.
    DBus session, system;
    Appearance appearance;
    FileDialog dialog;
    Tray tray;
} Buses;
extern Buses buses;

// ---- session.c

void buses_start(void);
void buses_stop(void);
// Handles what has arrived.
void buses_read(void);
// What to poll for reading, -1 where there is no bus.
enum { BUS_SOCKETS = 2 };
void buses_sockets(int fds[BUS_SOCKETS]);
// NULL when there is none.
DBus *session_bus(void);

// The desktop's helper for programs that may not know which desktop it is.
#define PORTAL_NAME "org.freedesktop.portal.Desktop"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"

// ---- appearance.c

void appearance_start(void);
// `otherwise` counts when the person has no preference.
bool appearance_prefers_dark(bool otherwise);
void appearance_answer(const DBusMessage *m);
void appearance_signal(const DBusMessage *m);

// ---- file_dialog.c and dialog_program.c

void file_dialog_start(void);
void file_dialog_answer(const DBusMessage *m);
void file_dialog_signal(const DBusMessage *m);
// The portal is gone, and its dialog with it.
void file_dialog_portal_lost(void);
// Something called desktop_wake(): it may have been the program that showed the dialog.
void file_dialog_woken(void);
// `path` is NULL when nothing was chosen.
void file_dialog_closed(char *path);
// Shows the dialog without the portal. False when there is no program for it.
bool dialog_program_start(void);

// ---- tray.c, tray_menu.c and tray_properties.c

#define TRAY_ITEM_PATH "/StatusNotifierItem"
#define TRAY_MENU_PATH "/MenuBar"
void tray_signal(const DBusMessage *m);
// Answers a call from the panel. False when it isn't for the tray.
bool tray_call(const DBusMessage *m);
bool tray_menu_call(const DBusMessage *m);
// Tells the panel that the menu is a new one.
void tray_menu_changed(void);
// The standard interfaces for reading an object's properties and its description.
bool tray_properties_call(const DBusMessage *m);
bool tray_introspect_call(const DBusMessage *m);
