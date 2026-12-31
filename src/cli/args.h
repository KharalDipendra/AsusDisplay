// The command line: what the user asked for, after checking.
#pragma once
#include "base/arena.h"

typedef enum {
    CMD_NONE,
    CMD_HELP,
    CMD_LIST,
    CMD_STATUS,
    CMD_FEATURES,
    CMD_GET,
    CMD_SET,
    CMD_DEBUG,
    CMD_CAPS,
    CMD_RAW,
    CMD_REPORT,
    CMD_COLOR_REPORT,
    CMD_ZENSCREEN,
    CMD_UPDATE,
    CMD_LIGHTBAR_STATUS,
    CMD_LIGHTBAR_WHITE,
    CMD_LIGHTBAR_FRONT_OFF,
    CMD_LIGHTBAR_RGB,
    CMD_LIGHTBAR_RGB_OFF,
    CMD_LIGHTBAR_PRESET,
    CMD_LIGHTBAR_OFF,
    CMD_PROFILE_LIST,
    CMD_PROFILE_SAVE,
    CMD_PROFILE_APPLY,
    CMD_PROFILE_DELETE,
    CMD_PROFILE_EXPORT,
    CMD_PROFILE_IMPORT,
    CMD_FIRMWARE_CHECK,
    CMD_ICC_LIST,
    CMD_ICC_INSTALL,
    CMD_DIAL_STATUS,
    CMD_DIAL_MODE,
    CMD_DIAL_VIBRATION,
    CMD_OS_INFO,
    CMD_OS_HDR,
    CMD_OS_ROTATE,
    CMD_OS_THEME,
    CMD_OS_TASKBAR,
} CommandId;

enum { MAX_ARGUMENTS = 4 };

typedef struct {
    CommandId command;
    // What follows the command, by position: as typed (NULL when left out), and as a number where
    // the command wants one.
    const char *text[MAX_ARGUMENTS];
    u32 number[MAX_ARGUMENTS];
    const char *display; // NULL when not given
    i64 bus;             // -1 when not given
    double sleep_mult;
    bool all, force, no_cache, json, verbose;
    const char *out,
        *download;   // color-report --out, firmware check --download; NULL when not given
    bool dwc, check; // profile export --dwc, update --check
} Args;

// `words` is the whole command line, the program first. True when there is a command to run.
// Otherwise the help text, the version or the complaint has been printed and `exit_code` is set: 0
// for help that was asked for, 2 for a mistake.
bool args_parse(Arena *a, const char *const *words, size_t count, Args *out, int *exit_code);
