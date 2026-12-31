// asusdisplay, the command-line tool. Exit codes: 0 done, 1 failed, 2 the command line makes no sense.
#include "commands.h"
#include <math.h>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>

// The arguments C hands to main() have lost every character outside the system's code page, so the original line is read again.
static const char *const *utf8_arguments(Arena *a, int *count, char **unused UNUSED) {
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), count);
    if (!wide) *count = 0;
    const char **words = NEW_ARRAY(a, const char *, *count + 1);
    for (int i = 0; i < *count; i++) words[i] = utf8_from16(a, wide[i]);
    LocalFree(wide);
    return words;
}
#else
static const char *const *utf8_arguments(Arena *a UNUSED, int *count UNUSED, char **argv) { return (const char *const *)argv; }
#endif

static bool no_monitors(Arena *a, Err *err) {
#ifdef _WIN32
    const char *usual = "check the monitor supports DDC/CI and it's enabled in the OSD";
#else
    const char *usual = "Load i2c-dev and install the udev rule (see README), or retry with -v";
#endif
    const char *hint = ddc_hint(a);
    return fail(err, "no DDC/CI monitors found. %s", hint ? hint : usual);
}

// Runs the command on every selected monitor. The first failure ends it.
static bool run_on_selected(Arena *a, const Args *args, Monitor *monitors, size_t count, Err *err) {
    size_t *picked, picked_count;
    if (!monitors_select(a, monitors, count, args->display, &picked, &picked_count, err)) return false;
    Json *results = json_array(a);
    for (size_t i = 0; i < picked_count; i++) {
        Monitor *m = &monitors[picked[i]];
        Json *result = NULL;
        if (!args->json && picked_count > 1) out_fmt("== %s (%s)\n", m->model, m->id);
        if (!monitor_command(a, m, args, &result, err)) return false;
        if (result) json_add(results, result);
        out_flush();  // the next monitor may take seconds
    }
    if (args->json && results->count) print_one_or_all(a, results);
    return true;
}

static bool run_on_monitors(Arena *a, const Args *args, Err *err) {
    DdcOptions options = {
        .bus = (int)MIN(args->bus, INT32_MAX),
        .sleep_multiplier = args->sleep_mult,
        .no_cache = args->no_cache,
        .verbose = args->verbose,
    };
    size_t count;
    Monitor *monitors = monitors_find(a, &options, &count);
    if (!count) return no_monitors(a, err);
    bool ok = true;
    if (args->command == CMD_LIST) list_monitors(a, monitors, count, args->json);
    else ok = run_on_selected(a, args, monitors, count, err);
    monitors_close(monitors, count);
    return ok;
}

// The app decides itself which bus to use and how long to wait, so a command with such wishes is done here.
static bool may_use_app(const Args *args) {
    return args->bus < 0 && !args->no_cache && !args->verbose && fabs(args->sleep_mult - 1.0) < 1e-15;
}

static bool run(Arena *a, const Args *args, Err *err) {
    switch (args->command) {
        case CMD_LIGHTBAR_STATUS: case CMD_LIGHTBAR_WHITE: case CMD_LIGHTBAR_FRONT_OFF: case CMD_LIGHTBAR_RGB: case CMD_LIGHTBAR_RGB_OFF:
        case CMD_LIGHTBAR_PRESET: case CMD_LIGHTBAR_OFF: return lightbar_command(a, args, err);
        case CMD_DIAL_STATUS: case CMD_DIAL_MODE: case CMD_DIAL_VIBRATION: return dial_command(a, args, err);
        case CMD_ICC_LIST: case CMD_ICC_INSTALL: return icc_command(a, args, err);
        case CMD_PROFILE_LIST: case CMD_PROFILE_DELETE: case CMD_PROFILE_EXPORT: case CMD_PROFILE_IMPORT: return profile_file_command(a, args, err);
        case CMD_OS_INFO: case CMD_OS_THEME: case CMD_OS_TASKBAR: return os_command(a, args, err);
        case CMD_UPDATE: return update_command(a, args, err);
        default: break;
    }
    AppAnswer answer = may_use_app(args) ? run_in_app(a, args, err) : APP_NOT_ASKED;
    return answer == APP_NOT_ASKED ? run_on_monitors(a, args, err) : answer == APP_DONE;
}

int main(int argc, char **argv) {
    Arena arena = {0};
    Args args;
    Err err;
    int exit_code = 0;
    const char *const *words = utf8_arguments(&arena, &argc, argv);
    if (args_parse(&arena, words, (size_t)argc, &args, &exit_code) && !run(&arena, &args, &err)) {
        err_fmt("error: %s\n", err.msg);
        exit_code = 1;
    }
    out_flush();
    arena_release(&arena);
    return exit_code;
}
