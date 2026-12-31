// The look of the widgets: palettes and the usual sizes.
#pragma once
#include "draw/pixels.h"

typedef struct {
    Color base, surface, overlay, hover; // backgrounds: window, card, control, below the mouse
    Color border_subtle, border_control;
    Color text, subtle, muted;               // from the most to the least prominent
    Color accent, accent_soft, accent_hover; // what is chosen, and the main button
    Color love, love_soft, love_hover;       // errors, and buttons that delete
    Color foam, gold;                        // good or busy, warning
    Color backdrop;                          // the veil behind a dialog
} Palette;

typedef enum {
    PALETTE_ROSE_PINE,
    PALETTE_ROSE_PINE_LIGHT,
    PALETTE_ROG,
    PALETTE_STANDARD,
    PALETTE_PROART,
    PALETTE_COUNT
} PaletteName;
const Palette *palette_named(PaletteName name);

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
#define RADIUS_PILL 999.0f // as round as the box allows

#define TYPE_BADGE 11.0f
#define TYPE_SECTION 11.5f
#define TYPE_META 12.0f
#define TYPE_NUM 13.0f
#define TYPE_BODY 14.0f
#define TYPE_MESSAGE 15.0f
#define TYPE_DIALOG 16.0f
#define TYPE_TITLE 20.0f

#define CONTROL_HEIGHT 32.0f // the least a finger or a shaky mouse needs
#define ROW_MIN_HEIGHT 44.0f
#define DROPDOWN_WIDTH 200.0f
