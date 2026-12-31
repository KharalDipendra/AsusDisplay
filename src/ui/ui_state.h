// Everything a Ui consists of. Each subject has a struct, and a header and a file of its own, which
// say what it is about.
#pragma once
#include "draw/canvas.h"
#include "hits.h"
#include "input.h"
#include "dropdown.h"
#include "scroll.h"
#include "tree.h"
#include "window_edges.h"

struct Ui {
    TextEngine *text;
    Canvas *canvas;
    const Palette *palette;

    // See run.c.
    int width, height; // pixels
    float scale;       // pixels per point
    bool needs_frame;
    bool repaint; // all of it, and not only what changed
    bool settling;
    Cursor cursor;

    Tree tree;           // the boxes of the frame in progress
    Hits hits;           // what is where in the picture on the screen
    Input input;         // mouse and keyboard
    Scrolling scrolling; // how far everything is scrolled
    Menu menu;           // the open dropdown
    WindowFrame window;  // title bar and edges
};
