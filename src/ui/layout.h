// Gives every box its size and place.
#pragma once
#include "tree.h"

typedef struct {
    // Pixels.
    int width, height;
    // Pixels per point.
    float scale;
} WindowSize;

void layout_tree(Node *root, WindowSize window);
// Once its parent has its place.
void layout_floating(Node *node, WindowSize window);
