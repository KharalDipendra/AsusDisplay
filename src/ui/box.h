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
typedef enum { ALIGN_STRETCH, ALIGN_START, ALIGN_CENTER, ALIGN_END } Align; // across the axis
typedef enum { PACK_START, PACK_CENTER, PACK_END, PACK_BETWEEN } Pack;      // along the axis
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
    u32 id; // from ui_id(); 0: the mouse does not notice it
    Cursor cursor;
    bool focusable; // can be reached with Tab

    // What is inside.
    Axis axis;
    float gap;
    Pad pad;
    Align align;
    Pack pack;
    bool wrap;   // continue on a new line when there is no room
    bool scroll; // cut off what does not fit and scroll it; needs an id

    // Its own size and place.
    float width, height;                                // 0: as large as the content
    float min_width, min_height, max_width, max_height; // 0: no limit
    bool grow;                                          // takes an equal share of the free room
    bool rigid;                                         // keeps its size when there is no room
    bool center; // in the middle of the free room across the parent's axis
    Floating floating;

    // What it looks like.
    Color fill, border;
    float border_width, radius;
    Pad line; // lines in the border's colour along single edges, as thick as given here
    Shadow shadow;
    float opacity; // 0 counts as 1
} Box;

void ui_box(Ui *ui, Box box); // opens

u32 ui_id(const Ui *ui, const char *name);

typedef struct {
    bool hovered;       // the mouse is over it, and not holding something else
    bool held;          // the left button went down on it and is still down
    bool pressed;       // ... in this very frame
    bool clicked;       // released over it, or Enter or Space while it has the keyboard
    bool focused;       // has the keyboard
    bool focus_visible; // ... and got it by keyboard, so it should show a ring
} Touch;
// What happened to the box with this id, as the person saw it: in the last picture.
Touch ui_touch(const Ui *ui, u32 id);

// A widget that reports something calls this, so that the page is drawn again with the result.
// Always true.
bool ui_acted(Ui *ui);
