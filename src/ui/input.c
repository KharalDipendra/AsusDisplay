#include "shell.h"
#include "ui_state.h"
#include "base/text.h"
#include <math.h>
#include <stdlib.h>

void input_start(Input *input) {
    *input = (Input){.mouse_x = -1, .mouse_y = -1};
}

void input_release(Input *input) {
    free(input->waiting.at);
}

// ---- the mouse

static const Hit *under_mouse(const Ui *ui) {
    return hits_under(&ui->hits, ui->input.mouse_x, ui->input.mouse_y);
}

static bool update_hover(Ui *ui) {
    Input *input = &ui->input;
    const Hit *hit = under_mouse(ui);
    u32 id = hit ? hit->id : 0, scroll = hit ? hit->scroll : 0;
    bool changed = id != input->hovered || scroll != input->hovered_scroll;
    input->hovered = id;
    input->hovered_scroll = scroll;
    return changed;
}

static void move_mouse(Ui *ui, int x, int y) {
    ui->input.mouse_x = x;
    ui->input.mouse_y = y;
}

static void press_button(Ui *ui, int clicks) {
    Input *input = &ui->input;
    const Hit *hit = under_mouse(ui);
    input->held = input->now.pressed = hit ? hit->id : 0;
    input->start_x = input->mouse_x;
    input->start_y = input->mouse_y;
    input->clicks = clicks;
    input->now.pointing = true;
    input->by_keyboard = false;
    input_focus(input, hit && hit->focusable ? hit->id : 0);
    if (!menu_has(&ui->menu, hit)) ui_close_menu(ui); // the press still counts for what is there
    scroll_bar_grab(ui);
}

static void release_button(Ui *ui) {
    const Hit *hit = under_mouse(ui);
    if (hit && hit->id == ui->input.held) ui->input.now.clicked = hit->id;
    ui->input.held = 0;
}

// One step for each event, however many lines the system makes of it.
static void turn_wheel_over_slider(Input *input, u32 slider, float lines, u8 mods) {
    if (input->wheel_rest * lines < 0) input->wheel_rest = 0; // turned around
    input->wheel_rest += lines;
    if (fabsf(input->wheel_rest) < 1) return;
    input->now.wheeled = slider;
    input->now.wheel_steps = input->wheel_rest > 0 ? 1 : -1;
    input->now.mods = mods;
    input->wheel_rest = 0;
}

// A slider under the mouse takes the wheel, otherwise the innermost area that can scroll. What lies
// below a menu or dialog is out of reach.
static void turn_wheel(Ui *ui, float lines, u8 mods) {
    const Input *input = &ui->input;
    const Hit *top = under_mouse(ui);
    if (!top) return;
    for (size_t i = ui->hits.count; i--;) {
        const Hit *hit = &ui->hits.at[i];
        if (hit->layer != top->layer) continue;
        if (!rect_contains(hit->visible, input->mouse_x, input->mouse_y)) continue;
        if (hit->kind == HIT_SLIDER) {
            turn_wheel_over_slider(&ui->input, hit->id, lines, mods);
            return;
        }
        if (hit->kind == HIT_SCROLL_AREA && scroll_by_wheel(ui, hit->id, lines)) return;
    }
}

// ---- the keyboard

void input_focus(Input *input, u32 id) {
    input->focus = id;
    input->focus_visible = false;
}

void ui_focus(Ui *ui, const char *id) {
    input_focus(&ui->input, ui_id(ui, id));
    ui_refresh(ui);
}

// To the next or the last control that can be reached, and from the last one to the first.
static void move_focus(Ui *ui, bool backwards) {
    const Hits *hits = &ui->hits;
    Layer lowest = hits_lowest_reachable(hits);
    const Hit *first = NULL, *last = NULL, *before = NULL, *after = NULL;
    bool passed = false;
    for (size_t i = 0; i < hits->count; i++) {
        const Hit *hit = &hits->at[i];
        if (!hit->focusable || hit->layer < lowest) continue;
        if (hit->id == ui->input.focus)
            passed = true;
        else if (!passed)
            before = hit;
        else if (!after)
            after = hit;
        if (!first) first = hit;
        last = hit;
    }
    const Hit *next = backwards ? before : after;
    if (!passed || !next) next = backwards ? last : first;
    if (!next) return;
    ui->input.focus = next->id;
    ui->input.focus_visible = true;
    scroll_into_view(ui, next);
}

// Whether Enter and Space work like a click for what has the keyboard.
static bool keys_click(const Ui *ui) {
    const Hit *focused = hits_find(&ui->hits, ui->input.focus);
    return focused && focused->focusable && focused->kind != HIT_FIELD && !ui->menu.open;
}

static bool is_repeated_click(int key, bool repeat) {
    return repeat && (key == KEY_ENTER || key == KEY_SPACE);
}

static void press_key(Ui *ui, int key, u8 mods) {
    Input *input = &ui->input;
    input->by_keyboard = true;
    if (key == KEY_TAB && !(mods & ~MOD_SHIFT)) {
        if (ui->menu.open)
            ui_close_menu(ui);
        else
            move_focus(ui, mods & MOD_SHIFT);
    } else if ((key == KEY_ENTER || key == KEY_SPACE) && !mods && keys_click(ui)) {
        input->now.clicked = input->focus;
    } else {
        input->now.key = key;
    }
    input->now.mods = mods;
}

// ---- events

// Returns whether widgets have to see it before the next event may be handled.
static bool handle(Ui *ui, const DesktopEvent *event) {
    Input *input = &ui->input;
    switch (event->kind) {
    case EV_MOUSE_MOVE:
        move_mouse(ui, event->mouse.x, event->mouse.y);
        input->now.pointing = true;
        input->by_keyboard = false;
        scroll_bar_drag(ui);
        return input->held != 0;
    case EV_MOUSE_LEAVE:
        if (!input->held) move_mouse(ui, -1, -1);
        return false;
    case EV_MOUSE_DOWN:
        move_mouse(ui, event->mouse.x, event->mouse.y);
        if (event->mouse.button != MOUSE_LEFT) return false;
        press_button(ui, event->mouse.clicks);
        return true;
    case EV_MOUSE_UP:
        move_mouse(ui, event->mouse.x, event->mouse.y);
        if (event->mouse.button != MOUSE_LEFT) return false;
        release_button(ui);
        return true;
    case EV_WHEEL: turn_wheel(ui, event->wheel.dy, event->wheel.mods); return true;
    case EV_KEY_DOWN:
        // Holding a button's key down is one click, not one for each time it repeats.
        if (is_repeated_click(event->key.code, event->key.repeat)) return false;
        press_key(ui, event->key.code, event->key.mods);
        return true;
    case EV_TEXT: copy_text(input->now.typed, sizeof input->now.typed, event->text); return true;
    case EV_BLUR: input->held = 0; return true;
    default: return false;
    }
}

// Whether handle() has a use for it. Others must not wait in line, because everything there costs a
// frame.
static bool is_input(DesktopEventKind kind) {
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

bool input_waiting(const Input *input) {
    return input->waiting.start < input->waiting.end;
}

static void put_in_line(EventsInLine *line, const DesktopEvent *event) {
    if (line->start == line->end) line->start = line->end = 0;
    if (line->end == line->room) {
        line->room = MAX(2 * line->room, 32);
        line->at = realloc(line->at, line->room * sizeof *line->at);
        if (!line->at) abort();
    }
    line->at[line->end++] = *event;
}

void ui_event(Ui *ui, const DesktopEvent *event) {
    Input *input = &ui->input;
    if (event->kind == EV_RESIZE) ui_repaint(ui);
    if (event->kind == EV_STATE || event->kind == EV_FOCUS) ui_refresh(ui);
    if (!is_input(event->kind)) return;

    bool only_move = event->kind == EV_MOUSE_MOVE || event->kind == EV_MOUSE_LEAVE;
    if (only_move && !input->held && !input_waiting(input)) {
        handle(ui, event);
        if (update_hover(ui)) ui_refresh(ui);
        return;
    }
    if (event->kind == EV_MOUSE_MOVE && input_waiting(input)) {
        DesktopEvent *last = &input->waiting.at[input->waiting.end - 1];
        if (last->kind == EV_MOUSE_MOVE) { // only the latest place counts
            *last = *event;
            return;
        }
    }
    put_in_line(&input->waiting, event);
}

// ---- frames

void input_next(Ui *ui, bool take) {
    Input *input = &ui->input;
    input->now = (FrameInput){0};
    while (take && input_waiting(input)) {
        const DesktopEvent *event = &input->waiting.at[input->waiting.start++];
        if (handle(ui, event)) break;
    }
    update_hover(ui);
}

bool input_match_picture(Ui *ui) {
    Input *input = &ui->input;
    const Hit *focused = hits_find(&ui->hits, input->focus);
    bool shut_out = focused && focused->layer < LAYER_DIALOG
                    && hits_lowest_reachable(&ui->hits) >= LAYER_DIALOG;
    if (!focused || shut_out) input_focus(input, 0);
    return update_hover(ui);
}

// ---- what widgets ask

Touch ui_touch(const Ui *ui, u32 id) {
    if (!id) return (Touch){0};
    const Input *input = &ui->input;
    bool held = input->held == id;
    return (Touch){
        .hovered = input->hovered == id && (held || !input->held),
        .held = held,
        .pressed = input->now.pressed == id,
        .clicked = input->now.clicked == id,
        .focused = input->focus == id,
        .focus_visible = input->focus == id && input->focus_visible,
    };
}

bool ui_acted(Ui *ui) {
    ui->input.now.acted = true;
    return true;
}

bool ui_key(Ui *ui, u8 mods, int key) {
    FrameInput *now = &ui->input.now;
    if (!key || now->key != key || now->mods != mods) return false;
    now->key = 0;
    return ui_acted(ui);
}
