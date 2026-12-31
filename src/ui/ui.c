// The frame: pages describe boxes, ui_frame_end() gives them their places (ui_layout.c) and paints
// them. What can be clicked is remembered while painting, so the next events are matched against
// the picture that is on the screen.
#include "core.h"
#include "base/buf.h"
#include "base/error.h"
#include <string.h>

#define MAX_DEPTH 64
#define MAX_FLOATING 16
#define SCROLL_BAR_ALPHA 0x90000000u
#define FNV_START 2166136261u // ids are FNV-1a hashes of the widgets' names
#define FNV_PRIME 16777619u

static struct {
    Canvas *canvas;
    Arena arena; // for this frame only
    int width, height;
    float scale;
    Node *root, *current;
    Node *floating[MAX_FLOATING]; // menus, dialogs and messages, in the order they were opened
    size_t floating_count;
    u32 seeds[MAX_DEPTH]; // ui_push_index()
    size_t seed_count;
    bool dirty, everything,
        settling; // settling: input was answered, so show the result before taking more
    Cursor cursor;
    WindowAsk ask;
    Edge ask_edge;
} ui = {.scale = 1, .dirty = true, .everything = true};

// ---- running it

bool ui_start(Err *err) {
    if (!text_start(err)) return false;
    ui.canvas = canvas_new();
    ui.dirty = ui.everything = true;
    return true;
}
void ui_stop(void) {
    canvas_free(ui.canvas);
    ui.canvas = NULL;
    arena_release(&ui.arena);
    input_forget();
    text_stop();
}

void ui_refresh(void) {
    ui.dirty = true;
}
void ui_repaint(void) {
    ui.dirty = ui.everything = true;
}
int ui_timeout(void) {
    return ui.dirty || input_pending() ? 0 : -1;
}

Cursor ui_cursor(void) {
    return ui.cursor;
}
void ui_ask(WindowAsk what, Edge edge) {
    ui.ask = what;
    ui.ask_edge = edge;
}
WindowAsk ui_window_ask(Edge *edge) {
    if (edge) *edge = ui.ask_edge;
    WindowAsk what = ui.ask;
    ui.ask = ASK_NOTHING;
    return what;
}

// ---- building the tree

float ui_scale(void) {
    return ui.scale;
}
int ui_px(float points) { // halves round down, so 1 point stays 1 pixel up to a scale of 1.5
    float pixels = points * ui.scale;
    return (int)(pixels + 0.4999f);
}
int ui_border_px(const Box *b) {
    return b->border_width > 0 ? MAX(ui_px(b->border_width), 1) : 0;
}

Arena *ui_arena(void) {
    return &ui.arena;
}
const char *ui_fmt(const char *fmt, ...) {
    Buf b = {.arena = &ui.arena};
    va_list args;
    va_start(args, fmt);
    buf_vfmt(&b, fmt, args);
    va_end(args);
    return buf_str(&b);
}

static u32 hash_bytes(u32 h, const void *bytes, size_t n) {
    for (const u8 *p = bytes; n--; p++)
        h = (h ^ *p) * FNV_PRIME;
    return h;
}
static u32 seed(void) {
    return ui.seed_count ? ui.seeds[ui.seed_count - 1] : FNV_START;
}

u32 ui_id(const char *name) {
    u32 h = hash_bytes(seed(), name, strlen(name));
    return h ? h : 1;
}
void ui_push_index(int index) {
    if (ui.seed_count == MAX_DEPTH) return;
    u32 h = hash_bytes(seed() ^ 0x9e3779b9u, &index,
                       sizeof index); // other than what a name of the same bytes gives
    ui.seeds[ui.seed_count++] = h;
}
void ui_pop_index(void) {
    if (ui.seed_count) ui.seed_count--;
}

Node *ui_current(void) {
    return ui.current;
}

Node *ui_add(NodeKind kind, Box b) {
    Node *n = NEW(&ui.arena, Node), *parent = ui.current;
    n->kind = kind;
    n->box = b;
    n->parent = parent;
    n->opacity = b.opacity > 0 ? b.opacity : 1;
    if (parent) {
        if (!b.floating) n->opacity *= parent->opacity;
        if (parent->last)
            parent->last->next = n;
        else
            parent->first = n;
        parent->last = n;
    }
    if (b.floating && ui.floating_count < MAX_FLOATING) ui.floating[ui.floating_count++] = n;
    return n;
}
Node *ui_open(Box b) {
    return ui.current = ui_add(NODE_BOX, b);
}
void ui_box(Box b) {
    ui_open(b);
}
void ui_reopen(Node *n) {
    ui.current = n;
}

void ui_end(void) {
    bool again = true;
    while (again && ui.current && ui.current->parent) {
        again = ui.current->closes_parent;
        ui.current = ui.current->parent;
    }
}

void ui_frame_begin(int width, int height, float scale) {
    if (scale != ui.scale || width != ui.width || height != ui.height) ui.everything = true;
    ui.width = width;
    ui.height = height;
    ui.scale = scale > 0 ? scale : 1;
    ui.dirty = false;
    ui.seed_count = ui.floating_count = 0;
    arena_reset(&ui.arena);
    input_next(!ui.settling);
    ui.settling = false;
    ui.current = NULL;
    ui.root = ui_open((Box){.axis = DOWN, .fill = palette->base});
}

// ---- painting

static Color faded(Color c, float opacity) {
    u32 alpha = (u32)((float)(c >> 24) * opacity + 0.5f);
    return alpha << 24 | (c & 0xffffff);
}
static Rect inset(Rect r, int by) {
    return (Rect){r.x + by, r.y + by, MAX(r.w - 2 * by, 0), MAX(r.h - 2 * by, 0)};
}

static void paint_shadow(const Node *n) {
    // {how far down, how much larger, blur}, twice each
    static const float shapes[][2][3] = {
        [SHADOW_SMALL] = {{1, 0, 3}, {1, -1, 2}}, [SHADOW_LARGE] = {{10, -3, 15}, {4, -4, 6}}};
    if (n->box.shadow == SHADOW_NONE) return;
    for (int i = 0; i < 2; i++) {
        const float *s = shapes[n->box.shadow][i];
        int larger = s[1] < 0 ? -ui_px(-s[1]) : ui_px(s[1]);
        Rect r = inset(n->at, -larger);
        r.y += ui_px(s[0]);
        draw_shadow(ui.canvas, r, s[2] * ui.scale, faded(0x1a000000, n->opacity));
    }
}

static void paint_background(const Node *n) {
    const Box *b = &n->box;
    paint_shadow(n);
    draw_box(ui.canvas, n->at,
             (BoxPaint){.fill = faded(b->fill, n->opacity),
                        .border = faded(b->border, n->opacity),
                        .border_width = ui_border_px(b),
                        .radius = b->radius * ui.scale});
}

static void paint_lines(const Node *n) {
    const Pad *line = &n->box.line;
    int left = ui_px(line->left), top = ui_px(line->top), right = ui_px(line->right),
        bottom = ui_px(line->bottom);
    BoxPaint paint = {.fill = faded(n->box.border, n->opacity)};
    Rect r = n->at;
    if (left) draw_box(ui.canvas, (Rect){r.x, r.y, left, r.h}, paint);
    if (top) draw_box(ui.canvas, (Rect){r.x, r.y, r.w, top}, paint);
    if (right) draw_box(ui.canvas, (Rect){r.x + r.w - right, r.y, right, r.h}, paint);
    if (bottom) draw_box(ui.canvas, (Rect){r.x, r.y + r.h - bottom, r.w, bottom}, paint);
}

// One line that is too long loses its end to an ellipsis.
static void paint_cut_text(const Node *n, int baseline) {
    const TextLine *t = n->text, *dots = text_shape("…", WEIGHT_REGULAR, t->size);
    float room = (float)n->at.w - dots->width;
    int end = 0;
    while (end < t->count && (end + 1 < t->count ? t->glyphs[end + 1].x : t->width) <= room)
        end++;
    while (end > 0 && t->glyphs[end - 1].space)
        end--;
    float width = end < t->count ? t->glyphs[end].x : t->width;
    Color color = faded(n->color, n->opacity);
    draw_text(ui.canvas, t, 0, end, (float)n->at.x, baseline, color);
    draw_text(ui.canvas, dots, 0, dots->count, (float)n->at.x + width, baseline, color);
}

static void paint_text(const Node *n) {
    const TextLine *t = n->text;
    int baseline = n->at.y + text_baseline(t->size, n->line_height);
    Color color = faded(n->color, n->opacity);
    if (n->one_line) {
        if (t->width > (float)n->at.w)
            paint_cut_text(n, baseline);
        else
            draw_text(ui.canvas, t, 0, t->count, (float)n->at.x, baseline, color);
        return;
    }
    for (int start = 0; start < t->count; baseline += n->line_height) {
        TextPiece piece = text_wrap(t, start, (float)n->at.w);
        draw_text(ui.canvas, t, piece.start, piece.end, (float)n->at.x, baseline, color);
        start = piece.next;
    }
}

// A rail with its filled part, and a round thumb on it.
static void paint_slider(const Node *n) {
    int thumb = ui_px(16), rail = ui_px(4), half = ui_px(8);
    Rect r = {n->at.x + half, n->at.y + (n->at.h - rail) / 2, n->at.w - 2 * half, rail}, filled = r;
    filled.w = (int)((float)r.w * n->ratio + 0.5f);
    draw_box(ui.canvas, r,
             (BoxPaint){.fill = faded(palette->border_control, n->opacity), .radius = (float)rail});
    draw_box(ui.canvas, filled,
             (BoxPaint){.fill = faded(palette->accent, n->opacity), .radius = (float)rail});
    Node knob = {
        .at = {n->at.x + (int)((float)(n->at.w - thumb) * n->ratio + 0.5f),
               n->at.y + (n->at.h - thumb) / 2, thumb, thumb},
        .opacity = n->opacity,
        .box = {.fill = palette->text,
                .border = palette->accent,
                .border_width = 2,
                .radius = RADIUS_PILL,
                .shadow = n->active ? SHADOW_SMALL : SHADOW_NONE},
    };
    paint_background(&knob);
}

static void paint_field(const Node *n) {
    const TextLine *t = n->text;
    Rect inner = {n->at.x + n->left, n->at.y, n->at.w - n->left - n->right, n->at.h};
    int top = n->at.y + (n->at.h - n->line_height) / 2, x = inner.x - (int)(n->scroll + 0.5f);
    draw_clip(ui.canvas, inner);
    if (n->select_to > n->select_from) {
        int from = x + (int)n->select_from, to = x + (int)(n->select_to + 0.999f);
        BoxPaint paint = {.fill = palette->accent_soft, .radius = 3 * ui.scale};
        draw_box(ui.canvas, (Rect){from, top, to - from, n->line_height}, paint);
    }
    draw_text(ui.canvas, t, 0, t->count, (float)x, top + text_baseline(t->size, n->line_height),
              faded(n->color, n->opacity));
    if (n->active && n->select_to <= n->select_from) {
        int height = ui_px(16), width = MAX(ui_px(1.5f), 1);
        Rect caret = {MIN(x + (int)(n->caret + 0.5f), inner.x + inner.w - width),
                      n->at.y + (n->at.h - height) / 2, width, height};
        draw_box(ui.canvas, caret, (BoxPaint){.fill = palette->accent});
    }
    draw_unclip(ui.canvas);
}

static void paint_focus_ring(const Node *n) {
    if (!n->box.focusable || n->kind == NODE_FIELD || !ui_touch(n->box.id).focus_visible) return;
    int gap = ui_px(2), width = MAX(ui_px(2), 1);
    float radius = n->box.radius > 0 ? n->box.radius + 4 : RADIUS_SM;
    draw_box(
        ui.canvas, inset(n->at, -gap - width),
        (BoxPaint){.border = palette->accent, .border_width = width, .radius = radius * ui.scale});
}

// Where the node can be touched. `scroll` is the scroll area around it.
static void remember_hit(const Node *n, Rect visible, int layer, u32 scroll) {
    const Box *b = &n->box;
    if (!b->id) return;
    input_add_hit((Hit){
        .id = b->id,
        .at = n->at,
        .visible = visible,
        .layer = layer,
        .cursor = b->cursor,
        .focusable = b->focusable,
        .field = n->kind == NODE_FIELD,
        .wheel = n->kind == NODE_SLIDER,
        .scroll = b->scroll ? b->id : scroll,
        .is_scroll = b->scroll,
    });
}

// Only shows while the mouse is over what it scrolls.
static void paint_scroll_bar(const Node *n, Rect visible, int layer) {
    u32 bar = scroll_bar_id(n->box.id);
    bool held = input.active == bar;
    if (input.hovered_scroll != n->box.id && !held) return;
    Rect thumb = scroll_thumb(n->at, scroll_area(n->box.id));
    if (!thumb.w) return;
    bool lit = held || input.hovered == bar;
    Color color = lit ? palette->muted : SCROLL_BAR_ALPHA | (palette->muted & 0xffffff);
    draw_box(ui.canvas, thumb, (BoxPaint){.fill = color, .radius = (float)thumb.w});
    Rect grab = {thumb.x - ui_px(3), thumb.y, thumb.w + 2 * ui_px(3), thumb.h};
    input_add_hit((Hit){.id = bar,
                        .at = grab,
                        .visible = rect_intersect(grab, visible),
                        .layer = layer,
                        .scroll = n->box.id});
}

static void paint(const Node *n, Rect visible, int layer, u32 scroll) {
    Rect seen = rect_intersect(n->at, visible);
    paint_background(n);
    remember_hit(n, seen, layer, scroll);
    switch (n->kind) {
    case NODE_TEXT: paint_text(n); break;
    case NODE_ICON:
        draw_icon(ui.canvas, n->icon, n->at.x, n->at.y, n->at.w, faded(n->color, n->opacity));
        break;
    case NODE_SLIDER: paint_slider(n); break;
    case NODE_FIELD: paint_field(n); break;
    case NODE_BOX: break;
    }
    bool clips = n->box.clip || n->box.scroll;
    Rect inner = clips ? rect_intersect(inset(n->at, ui_border_px(&n->box)), visible) : visible;
    if (clips) draw_clip(ui.canvas, inner);
    for (const Node *child = n->first; child; child = child->next) {
        if (!child->box.floating) paint(child, inner, layer, n->box.scroll ? n->box.id : scroll);
    }
    if (clips) draw_unclip(ui.canvas);
    paint_lines(n);
    paint_focus_ring(n);
    if (n->box.scroll) paint_scroll_bar(n, inner, layer);
}

// Messages lie above the page, menus above messages, dialogs above those, and a dialog's own menus
// above it.
static int layer_of(const Node *n) {
    if (n->box.floating == FLOAT_COVER) return LAYER_DIALOG;
    if (n->box.floating == FLOAT_BOTTOM_RIGHT) return LAYER_MESSAGE;
    for (const Node *p = n->parent; p; p = p->parent)
        if (p->box.floating == FLOAT_COVER) return LAYER_DIALOG_MENU;
    return LAYER_MENU;
}

#ifndef _WIN32
// The window has no system frame here, so its edges are ours. On Windows the system still handles
// them.
static void remember_edges(void) {
    int w = ui.width, h = ui.height, s = ui_px(6);
    const struct {
        Edge edge;
        Rect at;
        Cursor cursor;
    } edges[] = {
        {EDGE_TOP, {0, 0, w, s}, CURSOR_RESIZE_V},
        {EDGE_BOTTOM, {0, h - s, w, s}, CURSOR_RESIZE_V},
        {EDGE_LEFT, {0, 0, s, h}, CURSOR_RESIZE_H},
        {EDGE_RIGHT, {w - s, 0, s, h}, CURSOR_RESIZE_H},
        {EDGE_TOP_LEFT, {0, 0, s, s}, CURSOR_RESIZE_NWSE},
        {EDGE_BOTTOM_RIGHT, {w - s, h - s, s, s}, CURSOR_RESIZE_NWSE},
        {EDGE_TOP_RIGHT, {w - s, 0, s, s}, CURSOR_RESIZE_NESW},
        {EDGE_BOTTOM_LEFT, {0, h - s, s, s}, CURSOR_RESIZE_NESW},
    };
    for (size_t i = 0; i < COUNT(edges); i++) {
        input_add_hit((Hit){.id = EDGE_ID + (u32)edges[i].edge,
                            .at = edges[i].at,
                            .visible = edges[i].at,
                            .layer = LAYER_TOP,
                            .cursor = edges[i].cursor});
    }
}
static void window_edges(void) {
    if (!window_frame.drawn) return;
    if (!window_frame.maximized) remember_edges();
    draw_box(ui.canvas, (Rect){0, 0, ui.width, ui.height},
             (BoxPaint){.border = palette->border_subtle, .border_width = 1});
}
#else
static void window_edges(void) {}
#endif

static void paint_everything(void) {
    Rect window = {0, 0, ui.width, ui.height};
    input_clear_hits();
    layout_tree(ui.root, ui.width, ui.height);
    draw_begin(ui.canvas, ui.width, ui.height);
    paint(ui.root, window, LAYER_PAGE, 0);
    for (size_t i = 0; i < ui.floating_count; i++)
        layout_floating(ui.floating[i], ui.width, ui.height);
    for (int layer = LAYER_MESSAGE; layer <= LAYER_DIALOG_MENU; layer++) {
        for (size_t i = 0; i < ui.floating_count; i++) {
            if (layer_of(ui.floating[i]) == layer) paint(ui.floating[i], window, layer, 0);
        }
    }
    window_edges();
}

const Rect *ui_frame_end(u32 *pixels, int stride, size_t *count) {
    input_unused_key();
    *count = 0;
    if (input.acted) { // the pages have not seen the result: this picture is out of date
        ui.dirty = ui.settling = true;
        return NULL;
    }
    paint_everything();
    const Rect *changed = draw_end(ui.canvas, pixels, stride, ui.everything, count);
    ui.everything = false;
    text_end_frame();
    input_check_ids();
    if (input_update_hover()) ui.dirty = true;
    const Hit *under = input_find(input.active ? input.active : input.hovered);
    ui.cursor = under ? under->cursor : CURSOR_ARROW;
    window_frame = (WindowFrame){0};
    return changed;
}
