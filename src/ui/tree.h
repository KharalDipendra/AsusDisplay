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
    bool one_line; // ends with an ellipsis instead of continuing on a new line
} TextNode;
typedef struct {
    Icon icon;
    Color color;
} IconNode;
#define SLIDER_THUMB 16.0f // points; its middle never gets closer to the ends than half of this
typedef struct {
    float ratio; // 0 to 1
    bool held;
} SliderNode;
typedef struct {
    const TextLine *line;
    int line_height;
    Color color;
    bool focused;
    float scroll, caret, select_from, select_to; // pixels within the text
} FieldNode;

typedef struct Node Node;
struct Node {
    NodeKind kind;
    Box box; // as the widget described it, in points
    Node *parent, *first, *last, *next;
    float opacity;      // everything around it included
    bool closes_parent; // ui_end() closes the box around it too
    bool holds_rows;    // a card, or something inside one that takes rows
    int row_count;

    // From here on, everything is in pixels and filled in by the layout.
    struct {
        int left, top, right, bottom;
    } inset;            // taken by padding, border and lines
    int gap;            // between children
    int want, least;    // the width it would like, and the least it accepts
    int content_height; // of the children, before scrolling
    Rect at;            // where it ended up
    ScrollArea *scroll; // when the box scrolls

    union { // for each kind other than NODE_BOX
        TextNode text;
        IconNode icon;
        SliderNode slider;
        FieldNode field;
    };
};

typedef struct {
    Arena arena; // for this frame only
    Node *root;
    Node *current;      // the box that is open
    Node *floating[16]; // menus, dialogs and messages, in the order they were opened
    size_t floating_count;
    u32 seeds[64]; // of ui_push_index(): what the hash of an id starts with
    size_t seed_count;
} Tree;

void tree_start(Ui *ui); // drops the last frame's boxes and opens the one around all others
void tree_release(Tree *tree);

Node *ui_add(Ui *ui, NodeKind kind, Box box); // at the current place, with nothing in it
Node *ui_open(Ui *ui, Box box);               // open until ui_end()
void ui_reopen(Ui *ui, Node *node);           // goes on inside a box that was left

// Whole pixels. Halves round down, so 1 point stays 1 pixel up to a scale of 1.5.
static inline int to_pixels(float points, float scale) {
    float pixels = points * scale;
    return (int)(pixels + 0.4999f);
}
int border_pixels(const Box *box, float scale); // one that is there never vanishes
