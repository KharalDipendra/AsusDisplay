#include "ui_state.h"
#include "base/types.h"

#define LINE_HEIGHT 26.0f // points per line of the wheel
#define BAR_WIDTH 6.0f    // points, like the next two
#define BAR_MARGIN 3.0f   // around the bar
#define LEAST_HANDLE 28.0f

ScrollArea *scroll_area(Scrolling *scrolling, u32 id) {
    ScrollArea *oldest = &scrolling->areas[0];
    scrolling->clock++;
    for (size_t i = 0; i < COUNT(scrolling->areas); i++) {
        ScrollArea *area = &scrolling->areas[i];
        if (area->id == id) {
            area->last_used = scrolling->clock;
            return area;
        }
        if (area->last_used < oldest->last_used) oldest = area;
    }
    *oldest = (ScrollArea){.id = id, .last_used = scrolling->clock};
    return oldest;
}

static float furthest(const ScrollArea *area) {
    return (float)MAX(area->content - area->view, 0);
}

void scroll_to(ScrollArea *area, float offset) {
    area->offset = CLAMP(offset, 0, furthest(area));
}

// ---- the bar

u32 scroll_bar_id(u32 area) {
    return area ^ 0x5bd1e995;
}

Rect scroll_bar_handle(const ScrollArea *area, Rect at, float scale) {
    if (area->content <= area->view || area->view <= 0) return (Rect){0};
    int width = to_pixels(BAR_WIDTH, scale), margin = to_pixels(BAR_MARGIN, scale);
    int track = at.h - 2 * margin;
    int share = (int)((i64)track * area->view / area->content);
    int height = MIN(MAX(share, to_pixels(LEAST_HANDLE, scale)), track);
    int down = (int)((float)(track - height) * area->offset / furthest(area) + 0.5f);
    return (Rect){at.x + at.w - width - margin, at.y + margin + down, width, height};
}

// The area whose bar the button went down on.
static const Hit *held_area(const Ui *ui) {
    for (size_t i = 0; i < ui->hits.count; i++) {
        const Hit *hit = &ui->hits.at[i];
        if (hit->kind == HIT_SCROLL_AREA && scroll_bar_id(hit->id) == ui->input.held) return hit;
    }
    return NULL;
}

void scroll_bar_grab(Ui *ui) {
    const Hit *hit = held_area(ui);
    if (!hit) return;
    Rect handle = scroll_bar_handle(scroll_area(&ui->scrolling, hit->id), hit->at, ui->scale);
    ui->scrolling.bar_grip = (float)(ui->input.mouse_y - handle.y);
}

void scroll_bar_drag(Ui *ui) {
    const Hit *hit = held_area(ui);
    if (!hit) return;
    ScrollArea *area = scroll_area(&ui->scrolling, hit->id);
    int margin = to_pixels(BAR_MARGIN, ui->scale);
    int track = hit->at.h - 2 * margin - scroll_bar_handle(area, hit->at, ui->scale).h;
    float down = (float)(ui->input.mouse_y - hit->at.y - margin) - ui->scrolling.bar_grip;
    if (track > 0) scroll_to(area, down / (float)track * furthest(area));
}

// ---- wheel and keyboard

bool scroll_by_wheel(Ui *ui, u32 id, float lines) {
    ScrollArea *area = scroll_area(&ui->scrolling, id);
    if (furthest(area) <= 0) return false;
    scroll_to(area, area->offset - lines * LINE_HEIGHT * ui->scale);
    return true;
}

// The widest area that can be reached.
static ScrollArea *main_area(Ui *ui) {
    const Hit *widest = NULL;
    Layer lowest = hits_lowest_reachable(&ui->hits);
    for (size_t i = 0; i < ui->hits.count; i++) {
        const Hit *hit = &ui->hits.at[i];
        if (hit->kind != HIT_SCROLL_AREA || hit->layer < lowest) continue;
        if (!widest || hit->at.w > widest->at.w) widest = hit;
    }
    return widest ? scroll_area(&ui->scrolling, widest->id) : NULL;
}

void scroll_by_key(Ui *ui, int key) {
    ScrollArea *area = main_area(ui);
    if (!area) return;
    float page = 0.9f * (float)area->view, line = 2 * LINE_HEIGHT * ui->scale;
    switch (key) {
    case KEY_PAGE_DOWN: scroll_to(area, area->offset + page); break;
    case KEY_PAGE_UP: scroll_to(area, area->offset - page); break;
    case KEY_DOWN: scroll_to(area, area->offset + line); break;
    case KEY_UP: scroll_to(area, area->offset - line); break;
    case KEY_HOME: scroll_to(area, 0); break;
    case KEY_END: scroll_to(area, furthest(area)); break;
    default: break;
    }
}

void scroll_into_view(Ui *ui, const Hit *hit) {
    const Hit *around = hits_find(&ui->hits, hit->scroll);
    if (!around) return;
    ScrollArea *area = scroll_area(&ui->scrolling, around->id);
    int margin = to_pixels(SPACE_6, ui->scale);
    int above = around->at.y + margin - hit->at.y;
    int below = hit->at.y + hit->at.h + margin - (around->at.y + around->at.h);
    if (above > 0)
        scroll_to(area, area->offset - (float)above);
    else if (below > 0)
        scroll_to(area, area->offset + (float)below);
}
