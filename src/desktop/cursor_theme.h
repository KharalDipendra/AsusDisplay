// Mouse pointers from the cursor theme that the person chose.
#pragma once
#include "desktop_linux.h"
#include "base/arena.h"

typedef struct {
    int width, height;
    // The point that clicks.
    int hot_x, hot_y;
    // 0xAARRGGBB, premultiplied.
    u32 *pixels;
} CursorImage;

// Fills in the theme and size: the person's own choice in the environment, then what the settings
// say already, then a default.
void choose_cursor_theme(DesktopSettings *s);
// The picture nearest to `size` pixels. False when the theme has no such pointer.
bool cursor_load(Arena *a, Cursor c, const char *theme, int size, CursorImage *out);
// The pictures in one file of a theme.
bool cursor_parse(Arena *a, Bytes file, int size, CursorImage *out);
