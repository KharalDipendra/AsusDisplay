// The keys of a keyboard: how the program numbers them, and the names that the file of shortcuts
// and the pages use.
#pragma once
#include "types.h"

// Letters, digits and punctuation are their unshifted ASCII code, letters in upper case. The rest
// start above ASCII.
typedef enum {
    KEY_NONE = 0,
    KEY_SPACE = ' ',
    KEY_ENTER = 256,
    KEY_ESCAPE,
    KEY_TAB,
    KEY_BACKSPACE,
    KEY_DELETE,
    KEY_INSERT,
    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_F1,
    KEY_F2,
    KEY_F3,
    KEY_F4,
    KEY_F5,
    KEY_F6,
    KEY_F7,
    KEY_F8,
    KEY_F9,
    KEY_F10,
    KEY_F11,
    KEY_F12,
} KeyCode;
enum { MOD_CTRL = 1, MOD_ALT = 2, MOD_SHIFT = 4, MOD_SUPER = 8 };

// "PageUp", "K". NULL for punctuation, which is its own name.
const char *key_name(int key);
// KEY_NONE for a name that means no key. Upper and lower case, white space around it and what the
// systems call the key ("prior", "ArrowUp") make no difference.
KeyCode key_by_name(const char *name);
