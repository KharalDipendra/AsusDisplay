// Colours, sizes and the two appearance settings: App Theme and Text Rendering.
#pragma once
#include "../base/base.h"
#include "../protocol/catalog.h"

typedef u32 Color;                                          // 0xAARRGGBB, not premultiplied

typedef struct {
    Color base, surface, overlay, hover, border_subtle, border_control;
    Color text, subtle, muted, accent, accent_soft, accent_hover;
    Color foam, gold, love, love_soft, love_hover;          // good or busy, warning, error
    Color backdrop;                                         // veil behind a dialog
} Palette;

// The active palette, so a colour reads as `palette->accent`. Never NULL.
extern const Palette *palette;

// The order the settings page shows them in.
typedef enum { THEME_ROSE_PINE, THEME_ROSE_PINE_LIGHT, THEME_ROG, THEME_STANDARD, THEME_PROART, THEME_AUTO, THEME_COUNT } Theme;
const char *theme_id(Theme t);                              // as stored in settings.json: "rose-pine", ...
const char *theme_label(Theme t);
bool theme_parse(const char *s, Theme *out);                // also takes the older names; false and Rosé Pine for anything unknown
void theme_apply(Theme t, ProductLine line);                // `line` of the active monitor decides what THEME_AUTO means

typedef enum { TEXT_GRAYSCALE, TEXT_SUBPIXEL, TEXT_AUTO, TEXT_RENDERING_COUNT } TextRendering;
const char *text_rendering_id(TextRendering r);             // "grayscale", "subpixel", "auto"
const char *text_rendering_label(TextRendering r);          // "Smooth", "ClearType", "System"
bool text_rendering_parse(const char *s, TextRendering *out);

// Sizes in points. Pixels are points times the window's scale.
#define SPACE_1 4.0f
#define SPACE_2 8.0f
#define SPACE_3 12.0f
#define SPACE_4 16.0f
#define SPACE_6 24.0f
#define SPACE_8 32.0f

#define RADIUS_SM 6.0f
#define RADIUS_MD 8.0f
#define RADIUS_LG 10.0f
#define RADIUS_XL 12.0f
#define RADIUS_PILL 999.0f                                  // as round as the box allows

#define TYPE_BADGE 11.0f
#define TYPE_SECTION 11.5f
#define TYPE_META 12.0f
#define TYPE_NUM 13.0f
#define TYPE_BODY 14.0f
#define TYPE_MESSAGE 15.0f
#define TYPE_DIALOG 16.0f
#define TYPE_TITLE 20.0f

#define CONTROL_HEIGHT 32.0f                                // the least a finger or a shaky mouse needs
#define ROW_MIN_HEIGHT 44.0f
#define DROPDOWN_WIDTH 200.0f
