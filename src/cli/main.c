// asusdisplay, the command-line tool. Exit codes: 0 done, 1 failed, 2 the command line makes no
// sense.
#include "args.h"
#include "commands.h"
#include "base/console.h"
#include "base/environment.h"

// Every command, and the function that carries it out.
static bool run(Arena *a, const Command *c, Err *err) {
    switch (c->id) {
    case CMD_LIST:
    case CMD_STATUS:
    case CMD_GET:
    case CMD_SET:
    case CMD_PROFILE_APPLY: return ask(a, c, err);

    case CMD_FEATURES: return on_monitors(a, c, show_features, err);
    case CMD_DEBUG: return on_monitors(a, c, show_missing, err);
    case CMD_CAPS: return on_monitors(a, c, show_capabilities, err);
    case CMD_RAW: return on_monitors(a, c, read_or_write_code, err);

    case CMD_REPORT: return on_monitors(a, c, show_report, err);
    case CMD_FIRMWARE_CHECK: return on_monitors(a, c, check_firmware, err);
    case CMD_COLOR_REPORT: return on_monitors(a, c, show_color_report, err);

    case CMD_PROFILE_LIST: return list_profiles(a, c, err);
    case CMD_PROFILE_SAVE: return on_monitors(a, c, save_profile, err);
    case CMD_PROFILE_DELETE: return delete_profile(a, c, err);
    case CMD_PROFILE_EXPORT: return export_profile(a, c, err);
    case CMD_PROFILE_IMPORT: return import_profile(a, c, err);

    case CMD_LIGHTBAR_STATUS:
    case CMD_LIGHTBAR_WHITE:
    case CMD_LIGHTBAR_FRONT_OFF:
    case CMD_LIGHTBAR_RGB:
    case CMD_LIGHTBAR_RGB_OFF:
    case CMD_LIGHTBAR_PRESET:
    case CMD_LIGHTBAR_OFF: return use_lightbars(a, c, err);

    case CMD_DIAL_STATUS:
    case CMD_DIAL_MODE:
    case CMD_DIAL_VIBRATION: return use_dials(a, c, err);

    case CMD_ZENSCREEN: return on_monitors(a, c, show_power, err);
    case CMD_OS_INFO: return show_system(a, c, err);
    case CMD_OS_HDR: return on_monitors(a, c, set_hdr, err);
    case CMD_OS_ROTATE: return on_monitors(a, c, rotate, err);
    case CMD_OS_THEME: return set_theme(a, c, err);
    case CMD_OS_TASKBAR: return set_taskbar(a, c, err);
    case CMD_ICC_LIST: return list_color_profiles(a, c, err);
    case CMD_ICC_INSTALL: return install_color_profile(a, c, err);

    case CMD_UPDATE: return update_program(a, c, err);
    }
    return fail(err, "this command does nothing");
}

int main(int argc, char **argv) {
    Arena arena = {0};
    Command command;
    Err err;
    int exit_code = 0;
    const char *const *words = program_arguments(&arena, &argc, argv);
    if (args_parse(&arena, words, (size_t)argc, &command, &exit_code)
        && !run(&arena, &command, &err)) {
        err_fmt("error: %s\n", err.msg);
        exit_code = 1;
    }
    out_flush();
    arena_release(&arena);
    return exit_code;
}
