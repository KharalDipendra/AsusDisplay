// Replacing the program by a newer release.
#include "commands.h"
#include "output.h"
#include "base/console.h"
#include "online/update.h"
#include <string.h>

static void print_release(const UpdateInfo *u) {
    out_fmt("Update available: %s -> %s (%s)\nRelease: %s\n", u->current, u->latest,
            install_label(u->kind), u->release_url);
}

static void print_download(const UpdateInfo *u) {
    if (!u->asset_name) return;
    out_fmt("Downloading %s", u->asset_name);
    if (u->asset_size) out_fmt(" (%.1f MB)", (double)u->asset_size / (1024 * 1024));
    out_puts("...\n");
    // It takes a while.
    out_flush();
}

static void show_check(Arena *a, const Command *c, const UpdateInfo *u) {
    if (c->json)
        print_json(a, update_json(a, u));
    else if (u->available)
        print_release(u);
    else
        out_fmt("AsusDisplay %s is up to date\n", u->current);
}

bool update_program(Arena *a, const Command *c, Err *err) {
    UpdateInfo u;
    UpdateOutcome done;
    if (!update_check(a, &u, err)) return false;
    if (c->update.only_check || !u.available) {
        show_check(a, c, &u);
        return true;
    }
    if (!c->json) {
        print_release(&u);
        print_download(&u);
    }
    if (!update_apply(a, &u, false, true, &done, err)) return false;
    Json *o = object_with(a, "update", update_json(a, &u));
    json_set(o, "applied", json_new_bool(a, done.restarting));
    json_set(o, "message", json_new_str(a, done.message));
    print_result(a, c, o, done.message);
    if (!c->json && !done.restarting && done.url && !strstr(done.message, done.url))
        out_fmt("Download: %s\n", done.url);
    return true;
}
