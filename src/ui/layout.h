// Gives every box its size and place.
#pragma once
#include "tree.h"

typedef struct {
    int width, height; // pixels
    float scale;       // pixels per point
} WindowSize;

void layout_tree(Node *root, WindowSize window);
void layout_floating(Node *node, WindowSize window); // once its parent has its place
