// Sizes and places. Widths go first, because the width of a text decides how many lines it takes.
// Everything is in whole pixels, so edges are always sharp.
#include "core.h"
#include "base/types.h"

#define EACH_CHILD(child, node) (Node *child = (node)->first; child; child = child->next)
static bool in_flow(const Node *n) {
    return n->box.floating == FLOAT_NONE;
}

static int limit(int size, float least, float most) {
    if (most > 0) size = MIN(size, ui_px(most));
    return MAX(size, ui_px(least));
}

// ---- widths

static void read_insets(Node *n) {
    const Box *b = &n->box;
    int border = ui_border_px(b);
    n->left = ui_px(b->pad.left) + border + ui_px(b->line.left);
    n->right = ui_px(b->pad.right) + border + ui_px(b->line.right);
    n->top = ui_px(b->pad.top) + border + ui_px(b->line.top);
    n->bottom = ui_px(b->pad.bottom) + border + ui_px(b->line.bottom);
    n->gap = ui_px(b->gap);
}

// From the leaves up: how wide each box would like to be.
static void want_widths(Node *n) {
    read_insets(n);
    int content = 0, count = 0;
    for
        EACH_CHILD (child, n) {
            want_widths(child);
            if (!in_flow(child)) continue;
            content = n->box.axis == DOWN ? MAX(content, child->want) : content + child->want;
            count++;
        }
    if (n->box.axis == ACROSS && count > 1) content += (count - 1) * n->gap;
    if (n->kind == NODE_TEXT) {
        content = (int)n->text->width;
        content += (float)content < n->text->width;
    }
    int width = n->box.width > 0 ? ui_px(n->box.width) : content + n->left + n->right;
    n->want = limit(width, n->box.min_width, n->box.max_width);
    n->least = n->box.rigid || n->box.width > 0 ? n->want : ui_px(n->box.min_width);
}

// Gives the free room to the children that grow. One whose share would be below its minimum gets
// the minimum, and the others share what is left after that.
static void grow_widths(Node *n, int room) {
    int growing = 0;
    for
        EACH_CHILD (child, n) {
            if (!in_flow(child)) continue;
            child->at.w = child->box.grow ? -1 : child->want;
            if (child->box.grow)
                growing++;
            else
                room -= child->want;
        }
    for (bool again = true; again && growing;) {
        again = false;
        for
            EACH_CHILD (child, n) {
                if (!in_flow(child) || child->at.w >= 0 || child->least <= room / growing) continue;
                child->at.w = child->least;
                room -= child->least;
                growing--;
                again = true;
                break;
            }
    }
    for
        EACH_CHILD (child, n) {
            if (!in_flow(child) || child->at.w >= 0) continue;
            child->at.w = MAX(room / growing, 0);
            room -= child->at.w;
            growing--;
        }
}

// Takes what is missing from the children, each in proportion to its size, but not below its
// minimum.
static void shrink_widths(Node *n, int missing) {
    while (missing > 0) {
        int available = 0;
        for
            EACH_CHILD (child, n)
                if (in_flow(child) && child->at.w > child->least) available += child->at.w;
        if (!available) return;
        int before = missing, part = missing;
        for
            EACH_CHILD (child, n) {
                if (!in_flow(child) || child->at.w <= child->least || !missing) continue;
                int cut = (int)(((i64)part * child->at.w + available - 1) / available);
                cut = MIN(cut, MIN(missing, child->at.w - child->least));
                child->at.w -= cut;
                missing -= cut;
            }
        if (missing == before) return;
    }
}

static bool stretches(const Node *parent, const Node *child) {
    return parent->box.align == ALIGN_STRETCH && !child->box.center;
}

// From the root down: the final widths.
static void give_widths(Node *n) {
    int inner = MAX(n->at.w - n->left - n->right, 0);
    if (n->box.axis == ACROSS && !n->box.wrap) {
        int gaps = 0, total = 0;
        for
            EACH_CHILD (child, n)
                gaps += in_flow(child) ? n->gap : 0;
        grow_widths(n, inner - MAX(gaps - n->gap, 0));
        for
            EACH_CHILD (child, n)
                total += in_flow(child) ? child->at.w + n->gap : 0;
        shrink_widths(n, total - n->gap - inner);
    } else {
        for
            EACH_CHILD (child, n) {
                bool fills = n->box.axis == DOWN && (stretches(n, child) || child->box.grow)
                             && child->box.width <= 0;
                bool column = n->box.axis == DOWN && child->box.center && child->box.max_width > 0;
                int width = fills || column
                                ? limit(inner, child->box.min_width, child->box.max_width)
                                : child->want;
                child->at.w = child->box.rigid ? width : MIN(width, inner);
            }
    }
    for
        EACH_CHILD (child, n)
            if (in_flow(child)) give_widths(child);
}

// ---- heights

static int text_lines(const Node *n) {
    if (n->one_line || !n->text->count) return 1;
    int lines = 0;
    for (int start = 0; start < n->text->count; lines++)
        start = text_wrap(n->text, start, (float)n->at.w).next;
    return lines;
}

// The children that fit on one line of a wrapping box, beginning with `first`. Returns the one
// after them.
static Node *line_end(const Node *n, Node *first, int inner, int *width, int *height) {
    *width = *height = 0;
    Node *child = first;
    for (; child; child = child->next) {
        if (!in_flow(child)) continue;
        int needed = child->at.w + (*width ? n->gap : 0);
        if (*width && *width + needed > inner) break;
        *width += needed;
        *height = MAX(*height, child->at.h);
    }
    return child;
}

// From the leaves up, now that all widths are known.
static void want_heights(Node *n) {
    int content = 0, count = 0;
    for
        EACH_CHILD (child, n) {
            if (!in_flow(child)) continue;
            want_heights(child);
            content = n->box.axis == DOWN ? content + child->at.h : MAX(content, child->at.h);
            count++;
        }
    if (n->box.axis == DOWN && count > 1) content += (count - 1) * n->gap;
    if (n->box.wrap) {
        int inner = n->at.w - n->left - n->right, width, height;
        content = 0;
        for (Node *line = n->first; line; content += height + (line ? n->gap : 0))
            line = line_end(n, line, inner, &width, &height);
    }
    if (n->kind == NODE_TEXT) content = text_lines(n) * n->line_height;
    if (n->kind == NODE_FIELD) content = n->line_height;
    n->content_height = content;
    int height = n->box.height > 0 ? ui_px(n->box.height) : content + n->top + n->bottom;
    n->at.h = limit(height, n->box.min_height, n->box.max_height);
}

// ---- places

static int leading_room(Pack pack, int room) {
    room = MAX(room, 0);
    return pack == PACK_CENTER ? room / 2 : pack == PACK_END ? room : 0;
}
static int align_offset(Align align, int room) {
    return align == ALIGN_CENTER ? room / 2 : align == ALIGN_END ? room : 0;
}

static void place(Node *n, int x, int y);

static void place_line(Node *n, Node *from, const Node *to, int x, int y, int room, int height) {
    int count = 0;
    for (Node *child = from; child != to; child = child->next)
        count += in_flow(child);
    int spread = n->box.pack == PACK_BETWEEN && count > 1 ? MAX(room, 0) / (count - 1) : 0;
    x += leading_room(n->box.pack, room);
    for (Node *child = from; child != to; child = child->next) {
        if (!in_flow(child)) continue;
        if (stretches(n, child) && child->box.height <= 0) child->at.h = height;
        place(child, x,
              y
                  + align_offset(child->box.center ? ALIGN_CENTER : n->box.align,
                                 height - child->at.h));
        x += child->at.w + n->gap + spread;
    }
}

static void place_across(Node *n, int x, int y, int inner_width, int inner_height) {
    int width, height;
    if (!n->box.wrap) {
        width = -n->gap;
        for
            EACH_CHILD (child, n)
                width += in_flow(child) ? child->at.w + n->gap : 0;
        place_line(n, n->first, NULL, x, y, inner_width - width, inner_height);
        return;
    }
    for (Node *line = n->first; line; y += height + n->gap) {
        Node *end = line_end(n, line, inner_width, &width, &height);
        place_line(n, line, end, x, y, inner_width - width, height);
        line = end;
    }
}

static void place_down(Node *n, int x, int y, int inner_width, int inner_height) {
    int room = inner_height + n->gap, growing = 0;
    for
        EACH_CHILD (child, n) {
            if (!in_flow(child)) continue;
            room -= n->gap + (child->box.grow ? 0 : child->at.h);
            growing += child->box.grow;
        }
    y += leading_room(n->box.pack, growing ? 0 : room);
    for
        EACH_CHILD (child, n) {
            if (!in_flow(child)) continue;
            if (child->box.grow) {
                child->at.h = MAX(room / growing, 0);
                room -= child->at.h;
                growing--;
            }
            place(child,
                  x
                      + align_offset(child->box.center ? ALIGN_CENTER : n->box.align,
                                     inner_width - child->at.w),
                  y);
            y += child->at.h + n->gap;
        }
}

static void place(Node *n, int x, int y) {
    n->at.x = x;
    n->at.y = y;
    int inner_width = n->at.w - n->left - n->right, inner_height = n->at.h - n->top - n->bottom;
    x += n->left;
    y += n->top;
    if (n->box.scroll) {
        ScrollArea *s = scroll_area(n->box.id);
        s->content = n->content_height;
        s->view = inner_height;
        scroll_to(s, s->offset); // the content may have become shorter
        y -= (int)(s->offset + 0.5f);
        inner_height = MAX(inner_height, n->content_height);
    }
    if (n->box.axis == DOWN)
        place_down(n, x, y, inner_width, inner_height);
    else
        place_across(n, x, y, inner_width, inner_height);
}

void layout_tree(Node *root, int width, int height) {
    want_widths(root);
    root->at.w = width;
    give_widths(root);
    want_heights(root);
    root->at.h = height;
    place(root, 0, 0);
}

// Keeps a menu inside the window, with a margin.
static int keep_inside(int start, int size, int window, int margin) {
    if (start + size > window) start = window - size - margin;
    return start < 0 ? margin : start;
}

void layout_floating(Node *n, int width, int height) {
    const Rect *parent = &n->parent->at;
    int margin = ui_px(SPACE_2);
    n->at.w = n->box.floating == FLOAT_COVER ? width : MIN(n->want, width - 2 * margin);
    give_widths(n);
    want_heights(n);
    switch (n->box.floating) {
    case FLOAT_COVER:
        n->at.h = height;
        place(n, 0, 0);
        break;
    case FLOAT_BELOW:
        place(n, keep_inside(parent->x, n->at.w, width, margin),
              keep_inside(parent->y + parent->h + ui_px(SPACE_1), n->at.h, height, margin));
        break;
    default: place(n, width - n->at.w - ui_px(SPACE_4), height - n->at.h - ui_px(SPACE_4));
    }
}
