#include "paint.h"
#include "layout.h"
#include "ui_state.h"
#include "base/types.h"

static int px(const Ui *ui, float points) {
    return to_pixels(points, ui->scale);
}

// ---- boxes

static void paint_shadow(Ui *ui, Rect at, Shadow shadow, float opacity) {
    // Each is two shadows on top of each other. In points.
    typedef struct {
        float down, larger, blur;
    } Part;
    static const Part PARTS[][2] = {
        [SHADOW_SMALL] = {{1, 0, 3}, {1, -1, 2}},
        [SHADOW_LARGE] = {{10, -3, 15}, {4, -4, 6}},
    };
    if (shadow == SHADOW_NONE) return;
    for (int i = 0; i < 2; i++) {
        const Part *part = &PARTS[shadow][i];
        int larger = part->larger < 0 ? -px(ui, -part->larger) : px(ui, part->larger);
        Rect r = rect_inset(at, -larger, -larger);
        r.y += px(ui, part->down);
        draw_shadow(ui->canvas, r, part->blur * ui->scale, color_fade(0x1a000000, opacity));
    }
}

static void paint_background(Ui *ui, const Node *node) {
    const Box *box = &node->box;
    paint_shadow(ui, node->at, box->shadow, node->opacity);
    draw_box(ui->canvas, node->at,
             (BoxPaint){.fill = color_fade(box->fill, node->opacity),
                        .border = color_fade(box->border, node->opacity),
                        .border_width = border_pixels(box, ui->scale),
                        .radius = box->radius * ui->scale});
}

static void paint_edge_lines(Ui *ui, const Node *node) {
    const Pad *line = &node->box.line;
    int left = px(ui, line->left), top = px(ui, line->top);
    int right = px(ui, line->right), bottom = px(ui, line->bottom);
    BoxPaint paint = {.fill = color_fade(node->box.border, node->opacity)};
    Rect at = node->at;
    if (left) draw_box(ui->canvas, (Rect){at.x, at.y, left, at.h}, paint);
    if (top) draw_box(ui->canvas, (Rect){at.x, at.y, at.w, top}, paint);
    if (right) draw_box(ui->canvas, (Rect){at.x + at.w - right, at.y, right, at.h}, paint);
    if (bottom) draw_box(ui->canvas, (Rect){at.x, at.y + at.h - bottom, at.w, bottom}, paint);
}

static void paint_focus_ring(Ui *ui, const Node *node) {
    const Box *box = &node->box;
    if (!box->focusable || node->kind == NODE_FIELD) return; // a field shows it with its border
    if (!ui_touch(ui, box->id).focus_visible) return;
    int width = MAX(px(ui, 2), 1), away = px(ui, 2) + width;
    float radius = box->radius > 0 ? box->radius + 4 : RADIUS_SM;
    draw_box(ui->canvas, rect_inset(node->at, -away, -away),
             (BoxPaint){.border = ui->palette->accent,
                        .border_width = width,
                        .radius = radius * ui->scale});
}

// ---- texts

// A line that is too long loses its end to an ellipsis.
static void paint_cut_line(Ui *ui, const TextLine *line, Rect at, int baseline, Color color) {
    const TextLine *dots = text_shape(ui->text, "…", WEIGHT_REGULAR, line->size);
    float room = (float)at.w - dots->width;
    int end = 0;
    while (end < line->count && text_x(line, end + 1) <= room)
        end++;
    while (end > 0 && line->glyphs[end - 1].space)
        end--;
    draw_text(ui->canvas, line, 0, end, (float)at.x, baseline, color);
    draw_text(ui->canvas, dots, 0, dots->count, (float)at.x + text_x(line, end), baseline, color);
}

static void paint_text_node(Ui *ui, const Node *node) {
    const TextNode *text = &node->text;
    const TextLine *line = text->line;
    Rect at = node->at;
    int baseline = at.y + text_baseline(ui->text, line->size, text->line_height);
    Color color = color_fade(text->color, node->opacity);
    if (text->one_line && line->width > (float)at.w) {
        paint_cut_line(ui, line, at, baseline, color);
    } else if (text->one_line) {
        draw_text(ui->canvas, line, 0, line->count, (float)at.x, baseline, color);
    } else {
        for (int start = 0; start < line->count; baseline += text->line_height) {
            TextPiece piece = text_wrap(line, start, (float)at.w);
            draw_text(ui->canvas, line, piece.start, piece.end, (float)at.x, baseline, color);
            start = piece.next;
        }
    }
}

// ---- controls with a look of their own

// A rail with its filled part, and a round thumb on it.
static void paint_slider(Ui *ui, const Node *node) {
    Rect at = node->at;
    float ratio = node->slider.ratio;
    int thumb = px(ui, SLIDER_THUMB), half = px(ui, SLIDER_THUMB / 2), rail = px(ui, 4);
    Rect whole = {at.x + half, at.y + (at.h - rail) / 2, at.w - 2 * half, rail}, filled = whole;
    filled.w = (int)((float)whole.w * ratio + 0.5f);
    BoxPaint paint = {.radius = (float)rail};
    paint.fill = color_fade(ui->palette->border_control, node->opacity);
    draw_box(ui->canvas, whole, paint);
    paint.fill = color_fade(ui->palette->accent, node->opacity);
    draw_box(ui->canvas, filled, paint);

    Node knob = {
        .at = {at.x + (int)((float)(at.w - thumb) * ratio + 0.5f), at.y + (at.h - thumb) / 2, thumb,
               thumb},
        .opacity = node->opacity,
        .box = {.fill = ui->palette->text,
                .border = ui->palette->accent,
                .border_width = 2,
                .radius = RADIUS_PILL,
                .shadow = node->slider.held ? SHADOW_SMALL : SHADOW_NONE},
    };
    paint_background(ui, &knob);
}

static void paint_field(Ui *ui, const Node *node) {
    const FieldNode *field = &node->field;
    const TextLine *line = field->line;
    Rect at = node->at;
    Rect inner = {at.x + node->inset.left, at.y, at.w - node->inset.left - node->inset.right, at.h};
    int top = at.y + (at.h - field->line_height) / 2;
    int x = inner.x - (int)(field->scroll + 0.5f); // of the start of the text
    bool selected = field->select_to > field->select_from;
    canvas_clip(ui->canvas, inner);
    if (selected) {
        int from = x + (int)field->select_from, to = x + (int)(field->select_to + 0.999f);
        draw_box(ui->canvas, (Rect){from, top, to - from, field->line_height},
                 (BoxPaint){.fill = ui->palette->accent_soft, .radius = 3 * ui->scale});
    }
    draw_text(ui->canvas, line, 0, line->count, (float)x,
              top + text_baseline(ui->text, line->size, field->line_height),
              color_fade(field->color, node->opacity));
    if (field->focused && !selected) {
        int height = px(ui, 16), width = MAX(px(ui, 1.5f), 1);
        int caret = MIN(x + (int)(field->caret + 0.5f), inner.x + inner.w - width);
        draw_box(ui->canvas, (Rect){caret, at.y + (at.h - height) / 2, width, height},
                 (BoxPaint){.fill = ui->palette->accent});
    }
    canvas_unclip(ui->canvas);
}

// ---- what is around a node

typedef struct {
    // What the clips leave of the window.
    Rect visible;
    Layer layer;
    // Id of the innermost scroll area, or 0.
    u32 scroll;
} Surroundings;

static HitKind hit_kind(const Node *node) {
    if (node->box.scroll) return HIT_SCROLL_AREA;
    if (node->kind == NODE_SLIDER) return HIT_SLIDER;
    return node->kind == NODE_FIELD ? HIT_FIELD : HIT_PLAIN;
}

static void add_hit(Ui *ui, const Node *node, const Surroundings *around) {
    const Box *box = &node->box;
    if (!box->id) return;
    hits_add(&ui->hits, (Hit){.kind = hit_kind(node),
                              .id = box->id,
                              .at = node->at,
                              .visible = rect_intersect(node->at, around->visible),
                              .layer = around->layer,
                              .cursor = box->cursor,
                              .focusable = box->focusable,
                              .scroll = box->scroll ? box->id : around->scroll});
}

// Only shows while the mouse is over what it scrolls.
static void paint_scroll_bar(Ui *ui, const Node *node, const Surroundings *inside) {
    u32 bar = scroll_bar_id(node->box.id);
    bool held = ui->input.held == bar;
    if (ui->input.hovered_scroll != node->box.id && !held) return;
    Rect handle = scroll_bar_handle(node->scroll, node->at, ui->scale);
    if (!handle.w) return;
    bool lit = held || ui->input.hovered == bar;
    const u32 half_seen = 0x90000000u, opaque = 0xff000000u;
    Color color = (lit ? opaque : half_seen) | (ui->palette->muted & 0xffffff);
    draw_box(ui->canvas, handle, (BoxPaint){.fill = color, .radius = (float)handle.w});
    Rect grab = rect_inset(handle, -px(ui, 3), 0); // easier to hit than to see
    hits_add(&ui->hits, (Hit){.id = bar,
                              .at = grab,
                              .visible = rect_intersect(grab, inside->visible),
                              .layer = inside->layer,
                              .scroll = node->box.id});
}

// ---- the tree

static void paint_content(Ui *ui, const Node *node) {
    switch (node->kind) {
    case NODE_BOX: break;
    case NODE_TEXT: paint_text_node(ui, node); break;
    case NODE_ICON:
        draw_icon(ui->canvas, node->icon.icon, node->at.x, node->at.y, node->at.w,
                  color_fade(node->icon.color, node->opacity));
        break;
    case NODE_SLIDER: paint_slider(ui, node); break;
    case NODE_FIELD: paint_field(ui, node); break;
    }
}

static void paint_node(Ui *ui, const Node *node, Surroundings around) {
    paint_background(ui, node);
    add_hit(ui, node, &around);
    paint_content(ui, node);

    Surroundings inside = around;
    if (node->scroll) {
        int border = border_pixels(&node->box, ui->scale);
        inside.visible = rect_intersect(rect_inset(node->at, border, border), around.visible);
        inside.scroll = node->box.id;
        canvas_clip(ui->canvas, inside.visible);
    }
    for (const Node *child = node->first; child; child = child->next)
        if (!child->box.floating) paint_node(ui, child, inside);
    if (node->scroll) canvas_unclip(ui->canvas);

    paint_edge_lines(ui, node);
    paint_focus_ring(ui, node);
    if (node->scroll) paint_scroll_bar(ui, node, &inside);
}

// Messages lie above the page, menus above messages, dialogs above those, and a dialog's own menus
// above it.
static Layer layer_of(const Node *floating) {
    if (floating->box.floating == FLOAT_COVER) return LAYER_DIALOG;
    if (floating->box.floating == FLOAT_BOTTOM_RIGHT) return LAYER_MESSAGE;
    for (const Node *node = floating->parent; node; node = node->parent)
        if (node->box.floating == FLOAT_COVER) return LAYER_DIALOG_MENU;
    return LAYER_MENU;
}

void paint_frame(Ui *ui) {
    Tree *tree = &ui->tree;
    WindowSize window = {ui->width, ui->height, ui->scale};
    layout_tree(tree->root, window);
    hits_clear(&ui->hits);
    canvas_begin(ui->canvas, ui->width, ui->height);
    Surroundings around = {.visible = {0, 0, ui->width, ui->height}, .layer = LAYER_PAGE};
    paint_node(ui, tree->root, around);

    for (size_t i = 0; i < tree->floating_count; i++)
        layout_floating(tree->floating[i], window);
    for (Layer layer = LAYER_MESSAGE; layer <= LAYER_DIALOG_MENU; layer++) {
        around.layer = layer;
        for (size_t i = 0; i < tree->floating_count; i++)
            if (layer_of(tree->floating[i]) == layer) paint_node(ui, tree->floating[i], around);
    }
    window_edges_paint(ui);
}
