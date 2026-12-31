// Shortcuts that work whichever window has the keyboard.
#pragma once
#include "base/error.h"
#include "base/keys.h"

// To be added to the MOD_ values, for what happens while the keys are held down. Without either it
// is as usual on the system: on Linux the shortcut comes again and again, on Windows only once.
enum { SHORTCUT_REPEATS = 16, SHORTCUT_ONCE = 32 };
// `id` comes back with EV_SHORTCUT.
bool shortcut_register(int id, u8 mods, int key, Err *err);
void shortcut_unregister(int id);
