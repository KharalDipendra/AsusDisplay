// The boxes of a frame. The widgets build this tree from the top down while the pages run; then
// layout.h gives every box its place, and paint.h draws it.
#pragma once
#include "box.h"
#include "scroll.h"
#include "base/arena.h"

typedef enum { NODE_BOX, NODE_TEXT, NODE_ICON, NODE_SLIDER, NODE_FIELD } NodeKind;

typedef struct {
    const TextLine *line;
    int line_height;
    Color color;
    // Ends with an ellipsis instead of continuing on a new line.
    bool one_line;
} TextNode;
typedef struct {
    Icon icon;
    Color color;
} IconNode;
// Points; its middle never gets closer to the ends than half of this.
#define SLIDER_THUMB 16.0f
typedef struct {
    // 0 to 1.
    float ratio;
    bool held;
} SliderNode;
typedef struct {
    const TextLine *line;
    int line_height;
    Color color;
    bool focused;
    // Pixels within the text.
    float scroll, caret, select_from, select_to;
} FieldNode;

typedef struct Node Node;
struct Node {
    NodeKind kind;
    // As the widget described it, in points.
    Box box;
    Node *parent, *first, *last, *next;
    // Everything around it included.
    float opacity;
    // ui_end() closes the box around it too.
    bool closes_parent;
    // A card, or something inside one that takes rows.
    bool holds_rows;
    int row_count;

    // From here on, everything is in pixels and filled in by the layout.

    // Taken by padding, border and lines.
    struct {
        int left, top, right, bottom;
    } inset;
    // Between children.
    int gap;
    // The width it would like, and the least it accepts.
    int want, least;
    // Of the children, before scrolling.
    int content_height;
    // Where it ended up.
    Rect at;
    // When the box scrolls.
    ScrollArea *scroll;

    // For each kind other than NODE_BOX.
    union {
        TextNode text;
        IconNode icon;
        SliderNode slider;
        FieldNode field;
    };
};

typedef struct {
    // For this frame only.
    Arena arena;
    Node *root;
    // The box that is open.
    Node *current;
    // Menus, dialogs and messages, in the order they were opened.
    Node *floating[16];
    size_t floating_count;
    // Of ui_push_index(): what the hash of an id starts with.
    u32 seeds[16];
    size_t seed_count;
} Tree;

// Drops the last frame's boxes and opens the one around all others.
void tree_start(Ui *ui);
void tree_release(Tree *tree);

// At the current place, with nothing in it.
Node *ui_add(Ui *ui, NodeKind kind, Box box);
// Open until ui_end().
Node *ui_open(Ui *ui, Box box);
// Goes on inside a box that was left.
void ui_reopen(Ui *ui, Node *node);

// Whole pixels. Halves round down, so 1 point stays 1 pixel up to a scale of 1.5.
static inline int to_pixels(float points, float scale) {
    float pixels = points * scale;
    return (int)(pixels + 0.4999f);
}
// One that is there never vanishes.
int border_pixels(const Box *box, float scale);
