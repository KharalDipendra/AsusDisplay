// A command line that has been read: which command, and what it was given.
//
// To add a command:
//   1. here: a CommandId, and a member of the union if it takes arguments or options of its own
//   2. grammar.c: its name, arguments and help in the table of its group
//   3. values.c: fill_command() puts what was typed into the member of the union
//   4. the file of its subject (see commands.h): the function that does it
//   5. main.c: run() calls that function
// The compiler complains when 3 or 5 is forgotten.
#pragma once
#include "remote/query.h"

typedef enum {
    CMD_LIST,
    CMD_STATUS,
    CMD_GET,
    CMD_SET,
    CMD_PROFILE_APPLY,

    CMD_FEATURES,
    CMD_DEBUG,
    CMD_CAPS,
    CMD_RAW,

    CMD_REPORT,
    CMD_FIRMWARE_CHECK,
    CMD_COLOR_REPORT,

    CMD_PROFILE_LIST,
    CMD_PROFILE_SAVE,
    CMD_PROFILE_DELETE,
    CMD_PROFILE_EXPORT,
    CMD_PROFILE_IMPORT,

    CMD_LIGHTBAR_STATUS,
    CMD_LIGHTBAR_WHITE,
    CMD_LIGHTBAR_FRONT_OFF,
    CMD_LIGHTBAR_RGB,
    CMD_LIGHTBAR_RGB_OFF,
    CMD_LIGHTBAR_PRESET,
    CMD_LIGHTBAR_OFF,

    CMD_DIAL_STATUS,
    CMD_DIAL_MODE,
    CMD_DIAL_VIBRATION,

    CMD_ZENSCREEN,
    CMD_OS_INFO,
    CMD_OS_HDR,
    CMD_OS_ROTATE,
    CMD_OS_THEME,
    CMD_OS_TASKBAR,
    CMD_ICC_LIST,
    CMD_ICC_INSTALL,

    CMD_UPDATE,
} CommandId;

// Words that the command itself has to understand are as typed: an effect, a mode, "on".
typedef struct {
    CommandId id;

    // Every command takes these.
    // Which monitors, as monitors_select() takes it. NULL for the first.
    const char *display;
    DdcOptions ddc;
    bool json;

    // By command. Those that are not here take nothing.
    union {
        // List, status, get, set and profile apply. The app that is running can do those as well.
        Query query;
        struct {
            bool all;
        } features;
        struct {
            const char *code;
            // NULL to read.
            const char *value;
        } raw;
        struct {
            // Where to put a newer one. NULL to look only.
            const char *folder;
        } firmware_check;
        struct {
            // NULL to print the summary only.
            const char *file;
        } color_report;
        struct {
            const char *name;
        } profile_save, profile_delete;
        struct {
            const char *name, *file;
            bool for_displaywidget;
        } profile_export;
        struct {
            const char *file;
        } profile_import;
        struct {
            u8 brightness;
            u16 kelvin;
        } lightbar_white;
        struct {
            const char *effect;
            u8 r, g, b;
        } lightbar_rgb;
        struct {
            const char *name;
        } lightbar_preset;
        struct {
            const char *mode;
        } dial_mode;
        struct {
            const char *state;
        } dial_vibration, os_hdr, os_taskbar;
        struct {
            u16 degrees;
        } os_rotate;
        struct {
            const char *target, *mode;
        } os_theme;
        struct {
            const char *file;
        } icc_install;
        struct {
            bool only_check;
        } update;
    };
} Command;
