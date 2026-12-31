// What the parts of the widget layer share: ui_layout.c (sizes and places), ui_input.c (mouse, keyboard, scrolling), ui.c (building
// and painting a frame) and the widgets themselves (ui_widgets.c, ui_field.c, ui_window.c). Pages only need ui.h.
#pragma once
#include "draw/draw.h"
#include "ui.h"

#define DISABLED_OPACITY 0.4f

// ---------------------------------------------------------------- the tree of a frame

typedef enum { NODE_BOX, NODE_TEXT, NODE_ICON, NODE_SLIDER, NODE_FIELD } NodeKind;

typedef struct Node Node;
struct Node {
    NodeKind kind;
    Box box;                                                // as the widget described it, in points
    Node *parent, *first, *last, *next;
    float opacity;                                          // everything around it included
    bool closes_parent;                                     // ui_end() closes the box around it too
    bool holds_rows;                                        // a card, or something inside one that takes rows
    int rows;

    int left, top, right, bottom, gap;                      // pixels taken by padding, border and lines, and between children
    int want, least;                                        // the width it would like and the least it accepts
    int content_height;                                     // of the children, before scrolling
    Rect at;                                                // where it ended up

    Color color;                                            // text, icon
    const TextLine *text;                                   // NODE_TEXT and NODE_FIELD
    int line_height;
    bool one_line;
    Icon icon;
    float ratio;                                            // NODE_SLIDER: 0 to 1
    bool active;                                            // NODE_SLIDER: being dragged. NODE_FIELD: has the keyboard
    float scroll, caret, select_from, select_to;            // NODE_FIELD: pixels within the text
};

Node *ui_add(NodeKind kind, Box b);                         // a leaf at the current place
Node *ui_open(Box b);                                       // a box, open until ui_end()
Node *ui_current(void);
void ui_reopen(Node *n);                                    // goes on inside a box that was left
int ui_px(float points);                                    // whole pixels
int ui_border_px(const Box *b);                             // how thick its border is; one that is there never vanishes
float ui_scale(void);

void layout_tree(Node *root, int width, int height);
void layout_floating(Node *n, int width, int height);       // after its parent has its place

// ---------------------------------------------------------------- input

// Higher ones shut out what is below them, except messages.
enum { LAYER_PAGE, LAYER_MESSAGE, LAYER_MENU, LAYER_DIALOG, LAYER_DIALOG_MENU, LAYER_TOP };

// Everything on screen that the mouse or the keyboard can reach, in the order it was painted.
typedef struct {
    u32 id;
    Rect at, visible;                                       // the whole box, and what the clips around it leave of it
    int layer;
    Cursor cursor;
    bool focusable, field, wheel;                           // wheel: wants the mouse wheel for itself (a slider)
    u32 scroll;                                             // the scroll area around it; for the area itself, its own id
    bool is_scroll;
} Hit;

typedef struct { u32 id; float offset; int content, view; u64 last_used; } ScrollArea;  // pixels

typedef struct {
    int mouse_x, mouse_y;
    u32 hovered, active, focus;                             // ids; active: where the left button went down
    u32 hovered_scroll;                                     // the innermost scroll area under the mouse
    bool focus_visible;
    bool by_keyboard;                                       // the last thing used was the keyboard, not the mouse
    int start_x, start_y, clicks;                           // where and how the button went down
    // Of this frame only:
    u32 pressed, clicked, wheeled;
    int wheel_steps;
    int key;
    u8 mods;
    bool pointing;                                          // the mouse moved or was pressed
    bool reveal;                                            // scroll to the highlighted option of the open menu ...
    u32 reveal_id;                                          // ... which is this one
    char typed[32];
    bool acted;                                             // a widget reported something, so the page may look different now
} Input;
extern Input input;

void input_next(bool take);                                 // begins a frame and takes what it has to handle from the queue
bool input_pending(void);
void input_check_ids(void);                                 // after painting: lets go of what is no longer there
void input_forget(void);                                    // empties the queue and all state
void input_clear_hits(void);
void input_add_hit(Hit h);
const Hit *input_find(u32 id);
bool input_update_hover(void);                              // true when the mouse is over something else than before
void input_unused_key(void);                                // scrolls the page with keys that no widget wanted
void input_focus(u32 id);
bool input_acted(void);                                     // marks the frame; returns true for "return input_acted();"

ScrollArea *scroll_area(u32 id);                            // made when needed
u32 scroll_bar_id(u32 scroll);
void scroll_to(ScrollArea *s, float offset);                // or as far as the content goes
Rect scroll_thumb(Rect area, const ScrollArea *s);          // where the bar's handle is; empty when all fits

extern u32 open_menu;                                       // id of the open dropdown, or 0

// ---------------------------------------------------------------- the window itself

typedef struct { bool drawn, maximized; } WindowFrame;       // drawn: there is a title bar of our own
extern WindowFrame window_frame;                            // of this frame
#define EDGE_ID 0xed9e0000u                                 // ids of the window's edges: this plus an Edge
void ui_ask(WindowAsk what, Edge edge);
