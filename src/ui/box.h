// For making a widget that is not in ui.h: describe a box, ask what mouse and keyboard are doing to
// it, and put something into it.
//
//     bool ui_swatch(Ui *ui, const char *id, Color color, bool active) {
//         u32 swatch = ui_id(ui, id);
//         Touch touch = ui_touch(ui, swatch);
//         ui_box(ui, (Box){.id = swatch, .cursor = CURSOR_HAND, .width = 24, .height = 24,
//                          .radius = RADIUS_PILL, .fill = color});
//         ui_end(ui);
//         return touch.clicked && ui_acted(ui);
//     }
#pragma once
#include "base/types.h"
#include "desktop/window.h"
#include "ui.h"

typedef enum { ACROSS, DOWN } Axis;
// Across the axis.
typedef enum { ALIGN_STRETCH, ALIGN_START, ALIGN_CENTER, ALIGN_END } Align;
// Along the axis.
typedef enum { PACK_START, PACK_CENTER, PACK_END, PACK_BETWEEN } Pack;
typedef enum { SHADOW_NONE, SHADOW_SMALL, SHADOW_LARGE } Shadow;
// Out of the row and above the rest: below its parent, in the window's corner, or over all of it.
typedef enum { FLOAT_NONE, FLOAT_BELOW, FLOAT_BOTTOM_RIGHT, FLOAT_COVER } Floating;

typedef struct {
    float left, top, right, bottom;
} Pad;
#define PAD(x, y) ((Pad){(x), (y), (x), (y)})
#define PAD_ALL(p) ((Pad){(p), (p), (p), (p)})

// Whatever is left out is 0, and 0 always means the usual.
typedef struct {
    // From ui_id(); 0: the mouse does not notice it.
    u32 id;
    Cursor cursor;
    // Can be reached with Tab.
    bool focusable;

    // What is inside.
    Axis axis;
    float gap;
    Pad pad;
    Align align;
    Pack pack;
    // Continue on a new line when there is no room.
    bool wrap;
    // Cut off what does not fit and scroll it; needs an id.
    bool scroll;

    // Its own size and place.
    // 0: as large as the content.
    float width, height;
    // 0: no limit.
    float min_width, min_height, max_width, max_height;
    // Takes an equal share of the free room.
    bool grow;
    // Keeps its size when there is no room.
    bool rigid;
    // In the middle of the free room across the parent's axis.
    bool center;
    Floating floating;

    // What it looks like.
    Color fill, border;
    float border_width, radius;
    // Lines in the border's colour along single edges, as thick as given here.
    Pad line;
    Shadow shadow;
    // 0 counts as 1.
    float opacity;
} Box;

// Opens.
void ui_box(Ui *ui, Box box);

u32 ui_id(const Ui *ui, const char *name);

typedef struct {
    // The mouse is over it, and not holding something else.
    bool hovered;
    // The left button went down on it and is still down.
    bool held;
    // ... in this very frame.
    bool pressed;
    // Released over it, or Enter or Space while it has the keyboard.
    bool clicked;
    // Has the keyboard.
    bool focused;
    // ... and got it by keyboard, so it should show a ring.
    bool focus_visible;
} Touch;
// What happened to the box with this id, as the person saw it: in the last picture.
Touch ui_touch(const Ui *ui, u32 id);

// A widget that reports something calls this, so that the page is drawn again with the result.
// Always true.
bool ui_acted(Ui *ui);
