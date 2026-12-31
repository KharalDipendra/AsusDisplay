// The window's title bar and edges, as far as they are more than a picture. On Linux the window has
// no system frame, so its edges are ours: window_edges_linux.c and window_edges_windows.c.
#pragma once
#include "run.h"

typedef struct {
    // Of this frame; drawn: there is a title bar of our own.
    bool drawn, maximized;
    // What the system should do with the window.
    WindowAsk ask;
} WindowFrame;

// Above everything else.
void window_edges_paint(Ui *ui);
// Asks for a new size when the button went down on one.
void window_edges_touch(Ui *ui);
