// Sizes and places. Widths go first, because the width of a text decides how many lines it takes.
// Everything is in whole pixels, so edges are always sharp.
#include "layout.h"
#include "base/types.h"

#define EACH_CHILD(child, node) for (Node *child = (node)->first; child; child = child->next)

static bool in_flow(const Node *node) {
    return node->box.floating == FLOAT_NONE;
}

// `least` and `most` are in points; 0 is no limit.
static int limit(int size, float least, float most, float scale) {
    if (most > 0) size = MIN(size, to_pixels(most, scale));
    return MAX(size, to_pixels(least, scale));
}

static int inner_width(const Node *node) {
    return node->at.w - node->inset.left - node->inset.right;
}

// ---- widths, from the leaves up: what each box would like

static void convert_insets(Node *node, float scale) {
    const Box *box = &node->box;
    const Pad *pad = &box->pad, *line = &box->line;
    int border = border_pixels(box, scale);
    node->inset.left = to_pixels(pad->left, scale) + border + to_pixels(line->left, scale);
    node->inset.right = to_pixels(pad->right, scale) + border + to_pixels(line->right, scale);
    node->inset.top = to_pixels(pad->top, scale) + border + to_pixels(line->top, scale);
    node->inset.bottom = to_pixels(pad->bottom, scale) + border + to_pixels(line->bottom, scale);
    node->gap = to_pixels(box->gap, scale);
}

static int round_up(float width) {
    int whole = (int)width;
    return (float)whole < width ? whole + 1 : whole;
}

static void want_widths(Node *node, float scale) {
    const Box *box = &node->box;
    convert_insets(node, scale);
    int content = 0, count = 0;
    EACH_CHILD (child, node) {
        want_widths(child, scale);
        if (!in_flow(child)) continue;
        content = box->axis == DOWN ? MAX(content, child->want) : content + child->want;
        count++;
    }
    if (box->axis == ACROSS && count > 1) content += (count - 1) * node->gap;
    if (node->kind == NODE_TEXT) content = round_up(node->text.line->width);

    int width = content + node->inset.left + node->inset.right;
    if (box->width > 0) width = to_pixels(box->width, scale);
    node->want = limit(width, box->min_width, box->max_width, scale);
    bool fixed = box->rigid || box->width > 0;
    node->least = fixed ? node->want : to_pixels(box->min_width, scale);
}

// ---- widths, from the root down: what each box gets

// Of a growing child that did not get its share yet.
enum { NO_WIDTH = -1 };

// One child whose equal share would be below its minimum, or NULL.
static Node *find_too_narrow(const Node *node, int share) {
    EACH_CHILD (child, node)
        if (in_flow(child) && child->at.w == NO_WIDTH && child->least > share) return child;
    return NULL;
}

// Gives the free room to the children that grow. One whose share would be below its minimum gets
// the minimum, and the others share what is left after that.
static void grow_widths(Node *node, int room) {
    int growing = 0;
    EACH_CHILD (child, node) {
        if (!in_flow(child)) continue;
        child->at.w = child->box.grow ? NO_WIDTH : child->want;
        if (child->box.grow)
            growing++;
        else
            room -= child->want;
    }
    while (growing) {
        Node *narrow = find_too_narrow(node, room / growing);
        if (!narrow) break;
        narrow->at.w = narrow->least;
        room -= narrow->least;
        growing--;
    }
    EACH_CHILD (child, node) {
        if (!in_flow(child) || child->at.w != NO_WIDTH) continue;
        child->at.w = MAX(room / growing, 0);
        room -= child->at.w;
        growing--;
    }
}

// Takes what is missing from the children, each in proportion to its size, but not below its
// minimum. Needs another round when somebody reached the minimum.
static void shrink_widths(Node *node, int missing) {
    while (missing > 0) {
        int available = 0;
        EACH_CHILD (child, node)
            if (in_flow(child) && child->at.w > child->least) available += child->at.w;
        if (!available) return;
        int to_take = missing;
        EACH_CHILD (child, node) {
            if (!in_flow(child) || child->at.w <= child->least) continue;
            i64 share = ((i64)to_take * child->at.w + available - 1) / available;
            int cut = MIN((int)share, MIN(missing, child->at.w - child->least));
            child->at.w -= cut;
            missing -= cut;
        }
        if (missing == to_take) return;
    }
}

static bool stretches(const Node *parent, const Node *child) {
    return parent->box.align == ALIGN_STRETCH && !child->box.center;
}

static void share_row(Node *node, int inner) {
    int gaps = 0, used = 0;
    EACH_CHILD (child, node)
        if (in_flow(child)) gaps += node->gap;
    grow_widths(node, inner - MAX(gaps - node->gap, 0));
    EACH_CHILD (child, node)
        if (in_flow(child)) used += child->at.w + node->gap;
    shrink_widths(node, used - node->gap - inner);
}

// The width of a child that does not have to share it with others.
static int width_alone(const Node *node, const Node *child, int inner, float scale) {
    const Box *box = &child->box;
    bool down = node->box.axis == DOWN;
    bool fills = down && (stretches(node, child) || box->grow) && box->width <= 0;
    bool is_column = down && box->center && box->max_width > 0;
    int width = child->want;
    if (fills || is_column) width = limit(inner, box->min_width, box->max_width, scale);
    return box->rigid ? width : MIN(width, inner);
}

static void give_widths(Node *node, float scale) {
    int inner = MAX(inner_width(node), 0);
    if (node->box.axis == ACROSS && !node->box.wrap) {
        share_row(node, inner);
    } else {
        EACH_CHILD (child, node)
            child->at.w = width_alone(node, child, inner, scale);
    }
    EACH_CHILD (child, node)
        if (in_flow(child)) give_widths(child, scale);
}

// ---- heights, from the leaves up, now that all widths are known

static int count_lines(const TextNode *text, int width) {
    if (text->one_line || !text->line->count) return 1;
    int count = 0;
    for (int start = 0; start < text->line->count; count++)
        start = text_wrap(text->line, start, (float)width).next;
    return count;
}

// One line of a box that wraps: the children from `first` up to, but not including, `end`.
typedef struct {
    Node *first, *end;
    int width, height;
} WrappedLine;

static WrappedLine take_line(const Node *node, Node *first, int inner) {
    WrappedLine line = {.first = first, .end = first};
    for (; line.end; line.end = line.end->next) {
        const Node *child = line.end;
        if (!in_flow(child)) continue;
        int needed = child->at.w + (line.width ? node->gap : 0);
        if (line.width && line.width + needed > inner) break;
        line.width += needed;
        line.height = MAX(line.height, child->at.h);
    }
    return line;
}

static int wrapped_height(const Node *node) {
    int height = 0, inner = inner_width(node);
    for (Node *next = node->first; next;) {
        WrappedLine line = take_line(node, next, inner);
        height += line.height + (line.end ? node->gap : 0);
        next = line.end;
    }
    return height;
}

static void want_heights(Node *node, float scale) {
    const Box *box = &node->box;
    int content = 0, count = 0;
    EACH_CHILD (child, node) {
        if (!in_flow(child)) continue;
        want_heights(child, scale);
        content = box->axis == DOWN ? content + child->at.h : MAX(content, child->at.h);
        count++;
    }
    if (box->axis == DOWN && count > 1) content += (count - 1) * node->gap;
    if (box->wrap) content = wrapped_height(node);
    if (node->kind == NODE_TEXT)
        content = count_lines(&node->text, node->at.w) * node->text.line_height;
    if (node->kind == NODE_FIELD) content = node->field.line_height;
    node->content_height = content;

    int height = content + node->inset.top + node->inset.bottom;
    if (box->height > 0) height = to_pixels(box->height, scale);
    node->at.h = limit(height, box->min_height, box->max_height, scale);
}

// ---- places, from the root down

// How far in the first child starts.
static int leading_room(Pack pack, int room) {
    room = MAX(room, 0);
    if (pack == PACK_CENTER) return room / 2;
    return pack == PACK_END ? room : 0;
}

static int align_offset(Align align, int room) {
    if (align == ALIGN_CENTER) return room / 2;
    return align == ALIGN_END ? room : 0;
}

static void place(Node *node, int x, int y);

// The children of one line, side by side. `room`: the width that they leave free.
static void place_line(Node *node, WrappedLine line, int x, int y, int room) {
    int count = 0, spread = 0;
    for (Node *child = line.first; child != line.end; child = child->next)
        count += in_flow(child);
    if (node->box.pack == PACK_BETWEEN && count > 1) spread = MAX(room, 0) / (count - 1);
    x += leading_room(node->box.pack, room);
    for (Node *child = line.first; child != line.end; child = child->next) {
        if (!in_flow(child)) continue;
        if (stretches(node, child) && child->box.height <= 0) child->at.h = line.height;
        Align align = child->box.center ? ALIGN_CENTER : node->box.align;
        place(child, x, y + align_offset(align, line.height - child->at.h));
        x += child->at.w + node->gap + spread;
    }
}

static void place_across(Node *node, int x, int y, int width, int height) {
    if (node->box.wrap) {
        for (Node *next = node->first; next;) {
            WrappedLine line = take_line(node, next, width);
            place_line(node, line, x, y, width - line.width);
            y += line.height + node->gap;
            next = line.end;
        }
        return;
    }
    WrappedLine line = {.first = node->first, .width = -node->gap, .height = height};
    EACH_CHILD (child, node)
        if (in_flow(child)) line.width += child->at.w + node->gap;
    place_line(node, line, x, y, width - line.width);
}

static void place_down(Node *node, int x, int y, int width, int height) {
    int room = height + node->gap, growing = 0;
    EACH_CHILD (child, node) {
        if (!in_flow(child)) continue;
        room -= node->gap + (child->box.grow ? 0 : child->at.h);
        growing += child->box.grow;
    }
    if (!growing) y += leading_room(node->box.pack, room);
    EACH_CHILD (child, node) {
        if (!in_flow(child)) continue;
        if (child->box.grow) {
            child->at.h = MAX(room / growing, 0);
            room -= child->at.h;
            growing--;
        }
        Align align = child->box.center ? ALIGN_CENTER : node->box.align;
        place(child, x + align_offset(align, width - child->at.w), y);
        y += child->at.h + node->gap;
    }
}

static void place(Node *node, int x, int y) {
    node->at.x = x;
    node->at.y = y;
    x += node->inset.left;
    y += node->inset.top;
    int width = inner_width(node), height = node->at.h - node->inset.top - node->inset.bottom;
    if (node->scroll) {
        ScrollArea *area = node->scroll;
        area->content = node->content_height;
        area->view = height;
        scroll_to(area, area->offset); // the content may have become shorter
        y -= (int)(area->offset + 0.5f);
        height = MAX(height, node->content_height);
    }
    if (node->box.axis == DOWN)
        place_down(node, x, y, width, height);
    else
        place_across(node, x, y, width, height);
}

// ---- whole trees

void layout_tree(Node *root, WindowSize window) {
    want_widths(root, window.scale);
    root->at.w = window.width;
    give_widths(root, window.scale);
    want_heights(root, window.scale);
    root->at.h = window.height;
    place(root, 0, 0);
}

// Keeps a menu inside the window, with a margin.
static int keep_inside(int start, int size, int window, int margin) {
    if (start + size > window) start = window - size - margin;
    return start < 0 ? margin : start;
}

void layout_floating(Node *node, WindowSize window) {
    const Rect *parent = &node->parent->at;
    int margin = to_pixels(SPACE_2, window.scale);
    bool covers = node->box.floating == FLOAT_COVER;
    node->at.w = covers ? window.width : MIN(node->want, window.width - 2 * margin);
    give_widths(node, window.scale);
    want_heights(node, window.scale);
    if (covers) {
        node->at.h = window.height;
        place(node, 0, 0);
    } else if (node->box.floating == FLOAT_BELOW) {
        int below = parent->y + parent->h + to_pixels(SPACE_1, window.scale);
        place(node, keep_inside(parent->x, node->at.w, window.width, margin),
              keep_inside(below, node->at.h, window.height, margin));
    } else { // FLOAT_BOTTOM_RIGHT
        int distance = to_pixels(SPACE_4, window.scale);
        place(node, window.width - node->at.w - distance, window.height - node->at.h - distance);
    }
}
