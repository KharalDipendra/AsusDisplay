// Whether the app starts by itself when the person logs in, straight into the tray. Linux: an entry
// in ~/.config/autostart. Windows: a value in the user's Run key.
#pragma once
#include "base/error.h"

bool autostart_enabled(void);
bool autostart_set(bool on, Err *err);
