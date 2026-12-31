// The two settings for how the app looks: App Theme and Text Rendering. Their names in
// settings.json and on the settings page. What they mean for the picture is decided in the app.
#pragma once
#include "base/types.h"

// In the order of the settings page.
typedef enum {
    THEME_ROSE_PINE,
    THEME_ROSE_PINE_LIGHT,
    THEME_ROG,
    THEME_STANDARD,
    THEME_PROART,
    THEME_AUTO, // follows the active monitor's product line
    THEME_COUNT
} Theme;
const char *theme_id(Theme theme); // "rose-pine", ...
const char *theme_label(Theme theme);
// Also takes the ids of older versions.
bool theme_from_id(const char *id, Theme *out);

typedef enum { TEXT_GRAYSCALE, TEXT_SUBPIXEL, TEXT_AUTO, TEXT_RENDERING_COUNT } TextRendering;
const char *text_rendering_id(TextRendering rendering);    // "grayscale", "subpixel", "auto"
const char *text_rendering_label(TextRendering rendering); // "Smooth", "ClearType", "System"
bool text_rendering_from_id(const char *id, TextRendering *out);
