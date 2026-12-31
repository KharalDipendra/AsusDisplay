// Mouse and keyboard. Events wait in line, and a frame takes at most one that a widget may answer
// to. So a quick click is never lost, and it always meets the picture that the person saw. Moves
// that change nothing do not cost a frame.
#pragma once
#include "hits.h"
#include "base/types.h"

// What the event of this frame was, for the widgets to answer to.
typedef struct {
    u32 pressed, clicked; // ids: the button went down there, or did all of a click
    u32 wheeled;          // the slider that the wheel was turned over
    int wheel_steps;      // 1 or -1
    int key;              // KeyCode; 0: none, or somebody has used it
    u8 mods;              // MOD_ keys that were down with the key or the wheel
    char typed[32];
    bool pointing; // the mouse moved or was pressed
    bool acted;    // a widget has reported something, so the page may look different now
} FrameInput;

typedef struct {
    DesktopEvent *at;
    size_t start, end, room;
} EventsInLine;

typedef struct {
    EventsInLine waiting;
    FrameInput now;

    int mouse_x, mouse_y; // -1 when it is not over the window
    u32 hovered;          // ids of what is under the mouse, and of the innermost scroll area there
    u32 hovered_scroll;
    float wheel_rest; // part of a step that a touchpad has moved so far

    u32 held; // where the left button went down; 0 when it is up
    int start_x, start_y;
    int clicks; // 2: it was a double click

    u32 focus; // what has the keyboard
    bool focus_visible;
    bool by_keyboard; // the last thing used was the keyboard, not the mouse
} Input;

void input_start(Input *input);
void input_release(Input *input);

bool input_waiting(const Input *input);
void input_next(Ui *ui, bool take); // begins a frame, and takes the next event if it may
// After painting: lets go of what is no longer there. Returns true when the mouse is over something
// else than before.
bool input_match_picture(Ui *ui);

void input_focus(Input *input, u32 id); // without a ring around it
