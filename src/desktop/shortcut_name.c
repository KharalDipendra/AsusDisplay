// What a shortcut is called when something is wrong with it.
#include "desktop.h"
#include "base/error.h"
#include "base/text.h"
#include <stdio.h>

#ifdef _WIN32
static const char SUPER[] = "Win+";
#else
static const char SUPER[] = "Super+";
#endif

static void key_name(int key, char out[16]) {
    static const char *const NAMES[] = {
        [KEY_ENTER - KEY_ENTER] = "Enter",     [KEY_ESCAPE - KEY_ENTER] = "Escape",
        [KEY_TAB - KEY_ENTER] = "Tab",         [KEY_BACKSPACE - KEY_ENTER] = "Backspace",
        [KEY_DELETE - KEY_ENTER] = "Delete",   [KEY_INSERT - KEY_ENTER] = "Insert",
        [KEY_UP - KEY_ENTER] = "Up",           [KEY_DOWN - KEY_ENTER] = "Down",
        [KEY_LEFT - KEY_ENTER] = "Left",       [KEY_RIGHT - KEY_ENTER] = "Right",
        [KEY_HOME - KEY_ENTER] = "Home",       [KEY_END - KEY_ENTER] = "End",
        [KEY_PAGE_UP - KEY_ENTER] = "Page Up", [KEY_PAGE_DOWN - KEY_ENTER] = "Page Down",
    };
    if (key >= KEY_F1 && key <= KEY_F12)
        snprintf(out, 16, "F%d", key - KEY_F1 + 1);
    else if (key >= KEY_ENTER && key < KEY_F1)
        copy_text(out, 16, NAMES[key - KEY_ENTER]);
    else if (key == KEY_SPACE)
        copy_text(out, 16, "Space");
    else
        snprintf(out, 16, "%c", key);
}

bool fail_shortcut(Err *err, u8 mods, int key, const char *why) {
    char name[16];
    key_name(key, name);
    return fail(err, "%s%s%s%s%s %s", mods & MOD_CTRL ? "Ctrl+" : "", mods & MOD_ALT ? "Alt+" : "",
                mods & MOD_SHIFT ? "Shift+" : "", mods & MOD_SUPER ? SUPER : "", name, why);
}
