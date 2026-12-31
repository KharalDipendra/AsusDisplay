// Building the tree, and the ids of what is in it.
#include "ui_state.h"
#include "base/buf.h"
#include <stdlib.h>
#include <string.h>

int border_pixels(const Box *box, float scale) {
    return box->border_width > 0 ? MAX(to_pixels(box->border_width, scale), 1) : 0;
}

// ---- opening and closing

void tree_start(Ui *ui) {
    Tree *tree = &ui->tree;
    arena_reset(&tree->arena);
    *tree = (Tree){.arena = tree->arena};
    tree->root = ui_open(ui, (Box){.axis = DOWN, .fill = ui->palette->base});
}

void tree_release(Tree *tree) {
    arena_release(&tree->arena);
}

static void append(Node *parent, Node *node) {
    if (parent->last)
        parent->last->next = node;
    else
        parent->first = node;
    parent->last = node;
}

Node *ui_add(Ui *ui, NodeKind kind, Box box) {
    Tree *tree = &ui->tree;
    Node *node = NEW(&tree->arena, Node), *parent = tree->current;
    node->kind = kind;
    node->box = box;
    node->parent = parent;
    node->opacity = box.opacity > 0 ? box.opacity : 1;
    if (box.scroll) node->scroll = scroll_area(&ui->scrolling, box.id);
    if (parent) append(parent, node);
    if (box.floating) {
        if (tree->floating_count < COUNT(tree->floating))
            tree->floating[tree->floating_count++] = node;
    } else if (parent) {
        node->opacity *= parent->opacity;
    }
    return node;
}

Node *ui_open(Ui *ui, Box box) {
    ui->tree.current = ui_add(ui, NODE_BOX, box);
    return ui->tree.current;
}

void ui_box(Ui *ui, Box box) {
    ui_open(ui, box);
}

void ui_reopen(Ui *ui, Node *node) {
    ui->tree.current = node;
}

void ui_end(Ui *ui) {
    Tree *tree = &ui->tree;
    bool again = true;
    while (again && tree->current->parent) { // the outermost box stays open
        again = tree->current->closes_parent;
        tree->current = tree->current->parent;
    }
}

// ---- ids

// An FNV-1a hash of the name.
#define FNV_START 2166136261u
#define FNV_PRIME 16777619u

static u32 hash_bytes(u32 hash, const char *bytes, size_t count) {
    for (size_t i = 0; i < count; i++)
        hash = (hash ^ (u8)bytes[i]) * FNV_PRIME;
    return hash;
}

static u32 current_seed(const Tree *tree) {
    return tree->seed_count ? tree->seeds[tree->seed_count - 1] : FNV_START;
}

u32 ui_id(const Ui *ui, const char *name) {
    u32 hash = hash_bytes(current_seed(&ui->tree), name, strlen(name));
    return hash ? hash : 1;
}

void ui_push_index(Ui *ui, int index) {
    Tree *tree = &ui->tree;
    if (tree->seed_count == COUNT(tree->seeds)) abort(); // a ui_pop_index() is missing somewhere
    // Not the same as what a name of these bytes would give.
    u32 start = current_seed(tree) ^ 0x9e3779b9u;
    tree->seeds[tree->seed_count++] = hash_bytes(start, (const char *)&index, sizeof index);
}

void ui_pop_index(Ui *ui) {
    if (ui->tree.seed_count) ui->tree.seed_count--;
}

// ---- memory

Arena *ui_arena(Ui *ui) {
    return &ui->tree.arena;
}

const char *ui_fmt(Ui *ui, const char *format, ...) {
    Buf text = {.arena = &ui->tree.arena};
    va_list args;
    va_start(args, format);
    buf_vfmt(&text, format, args);
    va_end(args);
    return buf_str(&text);
}
