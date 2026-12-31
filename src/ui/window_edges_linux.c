#include "ui_state.h"
#include "base/types.h"

#define EDGE_ID 0xed9e0000u // the ids of the edges are this plus an Edge
#define EDGE_WIDTH 6.0f     // points

static void add_edge(Ui *ui, Edge edge, Cursor cursor, Rect at) {
    hits_add(&ui->hits, (Hit){.id = EDGE_ID + (u32)edge,
                              .at = at,
                              .visible = at,
                              .layer = LAYER_WINDOW_EDGE,
                              .cursor = cursor});
}

// The corners come last, because they lie above the sides.
static void add_edges(Ui *ui) {
    int w = ui->width, h = ui->height, s = to_pixels(EDGE_WIDTH, ui->scale);
    add_edge(ui, EDGE_TOP, CURSOR_RESIZE_V, (Rect){0, 0, w, s});
    add_edge(ui, EDGE_BOTTOM, CURSOR_RESIZE_V, (Rect){0, h - s, w, s});
    add_edge(ui, EDGE_LEFT, CURSOR_RESIZE_H, (Rect){0, 0, s, h});
    add_edge(ui, EDGE_RIGHT, CURSOR_RESIZE_H, (Rect){w - s, 0, s, h});
    add_edge(ui, EDGE_TOP_LEFT, CURSOR_RESIZE_NWSE, (Rect){0, 0, s, s});
    add_edge(ui, EDGE_BOTTOM_RIGHT, CURSOR_RESIZE_NWSE, (Rect){w - s, h - s, s, s});
    add_edge(ui, EDGE_TOP_RIGHT, CURSOR_RESIZE_NESW, (Rect){w - s, 0, s, s});
    add_edge(ui, EDGE_BOTTOM_LEFT, CURSOR_RESIZE_NESW, (Rect){0, h - s, s, s});
}

void window_edges_paint(Ui *ui) {
    if (!ui->window.drawn) return;
    if (!ui->window.maximized) add_edges(ui);
    draw_box(ui->canvas, (Rect){0, 0, ui->width, ui->height},
             (BoxPaint){.border = ui->palette->border_subtle, .border_width = 1});
}

void window_edges_touch(Ui *ui) {
    u32 edge = ui->input.now.pressed - EDGE_ID;
    if (edge < EDGE_TOP || edge > EDGE_BOTTOM_RIGHT) return;
    ui->window.ask = (WindowAsk){ASK_RESIZE, (Edge)edge};
    ui->input.held = 0; // the system has the mouse from here on
}
