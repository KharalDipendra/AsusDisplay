// Checks GitHub for a newer release, verifies its SHA-256 and installs it the way this copy was
// installed.
#pragma once
#include "release.h"
#include "base/arena.h"
#include "base/error.h"

typedef struct {
    // The new version is in place, or gets there once this process has ended. Otherwise the user
    // has to do it, from `url`.
    bool restarting;
    const char *message, *url;
} UpdateOutcome;

bool update_check(Arena *a, UpdateInfo *out, Err *err);
// `relaunch_gui`: start the app again afterwards. `interactive`: the user is at a terminal, which
// is where the system may ask for a password.
bool update_apply(Arena *a, const UpdateInfo *u, bool relaunch_gui, bool interactive,
                  UpdateOutcome *out, Err *err);
