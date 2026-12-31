// Mouse and keyboard. Events wait in line, and a frame takes at most one that a widget may answer
// to. So a quick click is never lost, and it always meets the picture that the person saw. Moves
// that change nothing do not cost a frame.
#pragma once
#include "hits.h"
#include "base/types.h"

// What the event of this frame was, for the widgets to answer to.
typedef struct {
    // Ids: the button went down there, or did all of a click.
    u32 pressed, clicked;
    // The slider that the wheel was turned over.
    u32 wheeled;
    // 1 or -1.
    int wheel_steps;
    // KeyCode; 0: none, or somebody has used it.
    int key;
    // MOD_ keys that were down with the key or the wheel.
    u8 mods;
    char typed[32];
    // The mouse moved or was pressed.
    bool pointing;
    // A widget has reported something, so the page may look different.
    bool acted;
} FrameInput;

typedef struct {
    DesktopEvent *at;
    size_t start, end, room;
} EventsInLine;

typedef struct {
    EventsInLine waiting;
    FrameInput now;

    // -1 when it is not over the window.
    int mouse_x, mouse_y;
    // Ids of what is under the mouse, and of the innermost scroll area there.
    u32 hovered;
    u32 hovered_scroll;
    // Part of a step that a touchpad has moved so far.
    float wheel_rest;

    // Where the left button went down; 0 when it is up.
    u32 held;
    int start_x, start_y;
    // 2: it was a double click.
    int clicks;

    // What has the keyboard.
    u32 focus;
    bool focus_visible;
    // The last thing used was the keyboard, not the mouse.
    bool by_keyboard;
} Input;

void input_start(Input *input);
void input_release(Input *input);

bool input_waiting(const Input *input);
// Begins a frame, and takes the next event if it may.
void input_next(Ui *ui, bool take);
// After painting: lets go of what is no longer there. Returns true when the mouse is over something
// else than before.
bool input_match_picture(Ui *ui);

// Without a ring around it.
void input_focus(Input *input, u32 id);
