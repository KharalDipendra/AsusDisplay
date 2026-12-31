// Mouse, keyboard and scrolling. Events are queued and a frame handles at most one that a widget
// may answer to, so a quick click is never lost and always meets the picture that the person saw.
// Moves that change nothing do not cost a frame.
#include "core.h"
#include "base/text.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_HITS 1024
#define MAX_SCROLL_AREAS 32
#define WHEEL_LINE 26.0f // points per line of the wheel
#define BAR_MARGIN 3     // points between the scroll bar and the edges

Input input = {.mouse_x = -1, .mouse_y = -1};

static DesktopEvent *queue;
static size_t queue_start, queue_end, queue_room;
static Hit hits[MAX_HITS];
static size_t hit_count;
static ScrollArea scroll_areas[MAX_SCROLL_AREAS];
static u64 scroll_clock;
static float wheel_rest; // fraction of a wheel step that a touchpad has moved so far
static float bar_grip;   // where the scroll bar's handle was taken, from its top

// ---- what is where

void input_clear_hits(void) {
    hit_count = 0;
}
void input_add_hit(Hit h) {
    if (hit_count < MAX_HITS) hits[hit_count++] = h;
}

const Hit *input_find(u32 id) {
    for (size_t i = hit_count; id && i--;)
        if (hits[i].id == id) return &hits[i];
    return NULL;
}
static const Hit *hit_at(int x, int y) {
    for (size_t i = hit_count; i--;)
        if (rect_contains(hits[i].visible, x, y)) return &hits[i];
    return NULL;
}
// The lowest layer that the keyboard can reach: an open menu or dialog keeps it away from what is
// below.
static int lowest_layer(void) {
    int layer = LAYER_PAGE;
    for (size_t i = 0; i < hit_count; i++)
        if (hits[i].layer != LAYER_TOP) layer = MAX(layer, hits[i].layer);
    return layer >= LAYER_MENU ? layer : LAYER_PAGE;
}

bool input_update_hover(void) {
    const Hit *h = hit_at(input.mouse_x, input.mouse_y);
    u32 id = h ? h->id : 0, scroll = h ? h->scroll : 0;
    bool changed = id != input.hovered || scroll != input.hovered_scroll;
    input.hovered = id;
    input.hovered_scroll = scroll;
    return changed;
}

// ---- scrolling

ScrollArea *scroll_area(u32 id) {
    ScrollArea *oldest = &scroll_areas[0];
    for (size_t i = 0; i < MAX_SCROLL_AREAS; i++) {
        ScrollArea *s = &scroll_areas[i];
        if (s->id == id) {
            s->last_used = ++scroll_clock;
            return s;
        }
        if (s->last_used < oldest->last_used) oldest = s;
    }
    *oldest = (ScrollArea){.id = id, .last_used = ++scroll_clock};
    return oldest;
}
static float furthest(const ScrollArea *s) {
    return (float)MAX(s->content - s->view, 0);
}
void scroll_to(ScrollArea *s, float offset) {
    s->offset = CLAMP(offset, 0, furthest(s));
}

u32 scroll_bar_id(u32 scroll) {
    return scroll ^ 0x5bd1e995;
}

Rect scroll_thumb(Rect area, const ScrollArea *s) {
    if (s->content <= s->view || s->view <= 0) return (Rect){0, 0, 0, 0};
    int width = ui_px(6), margin = ui_px(BAR_MARGIN), track = area.h - 2 * margin;
    int height = MIN(MAX((int)((i64)track * s->view / s->content), ui_px(28)), track);
    int top = (int)((float)(track - height) * s->offset / furthest(s) + 0.5f);
    return (Rect){area.x + area.w - width - margin, area.y + margin + top, width, height};
}

static ScrollArea *grabbed_scroll(const Hit **area) {
    for (size_t i = 0; i < hit_count; i++) {
        if (!hits[i].is_scroll || scroll_bar_id(hits[i].id) != input.active) continue;
        *area = &hits[i];
        return scroll_area(hits[i].id);
    }
    return NULL;
}
static void drag_scroll_bar(void) {
    const Hit *area;
    ScrollArea *s = grabbed_scroll(&area);
    if (!s) return;
    int margin = ui_px(BAR_MARGIN), track = area->at.h - 2 * margin - scroll_thumb(area->at, s).h;
    float top = (float)(input.mouse_y - area->at.y - margin) - bar_grip;
    if (track > 0) scroll_to(s, top / (float)track * furthest(s));
}
static void grab_scroll_bar(void) {
    const Hit *area;
    const ScrollArea *s = grabbed_scroll(&area);
    if (s) bar_grip = (float)(input.mouse_y - scroll_thumb(area->at, s).y);
}

static void scroll_into_view(const Hit *h) {
    if (!h->scroll) return;
    ScrollArea *s = scroll_area(h->scroll);
    const Hit *area = input_find(h->scroll);
    if (!area) return;
    int margin = ui_px(SPACE_6), above = area->at.y + margin - h->at.y,
        below = h->at.y + h->at.h + margin - area->at.y - area->at.h;
    if (above > 0)
        scroll_to(s, s->offset - (float)above);
    else if (below > 0)
        scroll_to(s, s->offset + (float)below);
}

// A slider under the mouse takes the wheel, otherwise the innermost area that can scroll. What lies
// below a menu or dialog is out of reach.
static void turn_wheel(const DesktopEvent *e) {
    const Hit *top = hit_at(input.mouse_x, input.mouse_y);
    for (size_t i = hit_count; top && i--;) {
        const Hit *h = &hits[i];
        if (h->layer != top->layer || !rect_contains(h->visible, input.mouse_x, input.mouse_y))
            continue;
        if (h->wheel) {
            if (wheel_rest * e->wheel.dy < 0) wheel_rest = 0; // turned around
            wheel_rest += e->wheel.dy;
            if (fabsf(wheel_rest) < 1) return;
            input.mods = e->wheel.mods;
            input.wheel_steps =
                wheel_rest > 0
                    ? 1
                    : -1; // one step per event, however many lines the system makes of it
            input.wheeled = h->id;
            wheel_rest = 0;
            return;
        }
        if (!h->is_scroll) continue;
        ScrollArea *s = scroll_area(h->id);
        if (furthest(s) <= 0) continue;
        scroll_to(s, s->offset - e->wheel.dy * WHEEL_LINE * ui_scale());
        return;
    }
}

// The widest area is the page itself.
static ScrollArea *page_scroll(void) {
    const Hit *widest = NULL;
    int layer = lowest_layer();
    for (size_t i = 0; i < hit_count; i++) {
        if (!hits[i].is_scroll || hits[i].layer < layer) continue;
        if (!widest || hits[i].at.w > widest->at.w) widest = &hits[i];
    }
    return widest ? scroll_area(widest->id) : NULL;
}
void input_unused_key(void) {
    if (input.mods || !input.key) return;
    ScrollArea *s = page_scroll();
    if (!s) return;
    float page = 0.9f * (float)s->view, line = 2 * WHEEL_LINE * ui_scale();
    switch (input.key) {
    case KEY_PAGE_DOWN: scroll_to(s, s->offset + page); break;
    case KEY_PAGE_UP: scroll_to(s, s->offset - page); break;
    case KEY_DOWN: scroll_to(s, s->offset + line); break;
    case KEY_UP: scroll_to(s, s->offset - line); break;
    case KEY_HOME: scroll_to(s, 0); break;
    case KEY_END: scroll_to(s, furthest(s)); break;
    default: break;
    }
}

// ---- keyboard focus

void input_focus(u32 id) {
    input.focus = id;
    input.focus_visible = false;
}

void ui_focus(const char *id) {
    input_focus(ui_id(id));
    ui_repaint();
}

static void move_focus(bool backwards) {
    int layer = lowest_layer();
    const Hit *first = NULL, *last = NULL, *before = NULL, *after = NULL;
    bool passed = false;
    for (size_t i = 0; i < hit_count; i++) {
        const Hit *h = &hits[i];
        if (!h->focusable || h->layer < layer) continue;
        if (!first) first = h;
        if (h->id == input.focus)
            passed = true;
        else if (!passed)
            before = h;
        else if (!after)
            after = h;
        last = h;
    }
    const Hit *next = !passed     ? (backwards ? last : first)
                      : backwards ? (before ? before : last)
                                  : (after ? after : first);
    if (!next) return;
    input.focus = next->id;
    input.focus_visible = true;
    scroll_into_view(next);
}

// ---- events

static void press_button(const DesktopEvent *e) {
    const Hit *h = hit_at(input.mouse_x, input.mouse_y);
    input.active = input.pressed = h ? h->id : 0;
    input.start_x = input.mouse_x;
    input.start_y = input.mouse_y;
    input.clicks = e->mouse.clicks;
    input.pointing = true;
    input.by_keyboard = false;
    input_focus(h && h->focusable ? h->id : 0);
    bool in_menu =
        h && (h->id == open_menu || h->layer == LAYER_MENU || h->layer == LAYER_DIALOG_MENU);
    if (!in_menu) open_menu = 0; // and the press still counts for what is there
    grab_scroll_bar();
}
static void release_button(void) {
    const Hit *h = hit_at(input.mouse_x, input.mouse_y);
    if (h && h->id == input.active) input.clicked = h->id;
    input.active = 0;
}

static void press_key(const DesktopEvent *e) {
    const Hit *focused = input_find(input.focus);
    input.key = e->key.code;
    input.mods = e->key.mods;
    input.by_keyboard = true;
    if (e->key.code == KEY_TAB && !(e->key.mods & ~MOD_SHIFT)) {
        if (open_menu)
            open_menu = 0;
        else
            move_focus(e->key.mods & MOD_SHIFT);
        input.key = 0;
    } else if (focused && focused->focusable && !focused->field && !e->key.mods && !open_menu
               && (e->key.code == KEY_ENTER || e->key.code == KEY_SPACE)) {
        input.clicked = input.focus;
        input.key = 0;
    }
}

// Returns whether widgets have to see it before the next event may be handled.
static bool handle(const DesktopEvent *e) {
    switch (e->kind) {
    case EV_MOUSE_MOVE:
        input.mouse_x = e->mouse.x;
        input.mouse_y = e->mouse.y;
        input.pointing = true;
        input.by_keyboard = false;
        drag_scroll_bar();
        return input.active != 0;
    case EV_MOUSE_LEAVE:
        if (!input.active) input.mouse_x = input.mouse_y = -1;
        return false;
    case EV_MOUSE_DOWN:
    case EV_MOUSE_UP:
        input.mouse_x = e->mouse.x;
        input.mouse_y = e->mouse.y;
        if (e->mouse.button != MOUSE_LEFT) return false;
        if (e->kind == EV_MOUSE_DOWN)
            press_button(e);
        else
            release_button();
        return true;
    case EV_WHEEL: turn_wheel(e); return true;
    case EV_KEY_DOWN: press_key(e); return true;
    case EV_TEXT: copy_text(input.typed, sizeof input.typed, e->text); return true;
    case EV_BLUR: input.active = 0; return true;
    default: return false;
    }
}

// Whether handle() has a use for it. Others must not reach the queue, because everything in it
// costs a frame.
static bool matters(DesktopEventKind kind) {
    switch (kind) {
    case EV_MOUSE_MOVE:
    case EV_MOUSE_LEAVE:
    case EV_MOUSE_DOWN:
    case EV_MOUSE_UP:
    case EV_WHEEL:
    case EV_KEY_DOWN:
    case EV_TEXT:
    case EV_BLUR: return true;
    default: return false;
    }
}

void ui_event(const DesktopEvent *e) {
    if (e->kind == EV_PAINT || e->kind == EV_RESIZE) ui_repaint();
    if (e->kind == EV_STATE || e->kind == EV_FOCUS) ui_refresh();
    if (!matters(e->kind)) return;
    bool only_move = e->kind == EV_MOUSE_MOVE || e->kind == EV_MOUSE_LEAVE;
    if (only_move && !input.active && !input_pending()) {
        handle(e);
        if (input_update_hover()) ui_refresh();
        return;
    }
    if (e->kind == EV_MOUSE_MOVE && input_pending() && queue[queue_end - 1].kind == EV_MOUSE_MOVE) {
        queue[queue_end - 1] = *e; // only the latest place counts
        return;
    }
    if (queue_start == queue_end) queue_start = queue_end = 0;
    if (queue_end == queue_room) {
        queue_room = MAX(2 * queue_room, 32);
        DesktopEvent *more = realloc(queue, queue_room * sizeof *queue);
        if (!more) abort();
        queue = more;
    }
    queue[queue_end++] = *e;
}
bool input_pending(void) {
    return queue_start < queue_end;
}

void input_next(bool take) {
    input.pressed = input.clicked = input.wheeled = 0;
    input.wheel_steps = input.key = input.mods = 0;
    input.pointing = false;
    if (take) input.reveal = false; // otherwise the frame after a key press has yet to do it
    input.reveal_id = 0;
    input.typed[0] = 0;
    input.acted = false;
    while (take && input_pending() && !handle(&queue[queue_start++])) {
    }
    input_update_hover();
}

void input_check_ids(void) {
    const Hit *focused = input_find(input.focus);
    if (focused && focused->layer < LAYER_DIALOG && lowest_layer() >= LAYER_DIALOG) focused = NULL;
    if (!focused) input_focus(0);
    const Hit *option = input_find(input.reveal_id);
    if (option) {
        scroll_into_view(option);
        ui_refresh();
    }
    if (open_menu && !input_find(open_menu)) open_menu = 0;
}

void input_forget(void) {
    free(queue);
    queue = NULL;
    queue_start = queue_end = queue_room = 0;
    hit_count = 0;
    memset(scroll_areas, 0, sizeof scroll_areas);
    open_menu = 0;
    input = (Input){.mouse_x = -1, .mouse_y = -1};
    wheel_rest = 0;
}

bool input_acted(void) {
    return input.acted = true;
}

bool ui_key(u8 mods, int key) {
    if (!key || input.key != key || input.mods != mods) return false;
    input.key = 0;
    return input_acted();
}

Touch ui_touch(u32 id) {
    if (!id) return (Touch){0};
    bool held = input.active == id;
    return (Touch){
        .hovered = input.hovered == id && (held || !input.active),
        .held = held,
        .pressed = input.pressed == id,
        .clicked = input.clicked == id,
        .focused = input.focus == id,
        .focus_visible = input.focus == id && input.focus_visible,
    };
}
