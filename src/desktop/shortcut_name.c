// What a shortcut is called when something is wrong with it.
#include "desktop.h"
#include "base/error.h"

#ifdef _WIN32
static const char SUPER[] = "Win+";
#else
static const char SUPER[] = "Super+";
#endif

bool fail_shortcut(Err *err, u8 mods, int key, const char *why) {
    const char punctuation[] = {(char)key, 0}, *name = key_name(key);
    if (!name) name = punctuation;
    return fail(err, "%s%s%s%s%s %s", mods & MOD_CTRL ? "Ctrl+" : "", mods & MOD_ALT ? "Alt+" : "",
                mods & MOD_SHIFT ? "Shift+" : "", mods & MOD_SUPER ? SUPER : "", name, why);
}
