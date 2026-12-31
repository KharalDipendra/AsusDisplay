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
    // Pixels.
    int width, height;
    // Pixels per point.
    float scale;
    bool needs_frame;
    // All of it, and not only what changed.
    bool repaint;
    bool settling;
    Cursor cursor;

    // The boxes of the frame in progress.
    Tree tree;
    // What is where in the picture on the screen.
    Hits hits;
    // Mouse and keyboard.
    Input input;
    // How far everything is scrolled.
    Scrolling scrolling;
    // The open dropdown.
    Menu menu;
    // Title bar and edges.
    WindowFrame window;
};
