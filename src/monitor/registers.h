// The values a monitor keeps, by code, and what is known of them. Every message to the monitor
// takes a good 40 ms, so nothing is asked twice without need.
#pragma once
#include "bus/ddc.h"

typedef struct {
    Ddc *ddc;
    // The last value of each code, as read or as written.
    Vcp last[256];
    // The codes whose `last` still holds, and those that never change once read.
    CodeSet known, fixed;
    // Looking at the settings goes in rounds: the codes that were asked in this one, and why some
    // gave no value.
    CodeSet asked;
    const char *error[256];
    Arena errors;
    // Whether it answered in this round, or took a value; and as long as it did not, how many codes
    // got no answer at all, and why the last one did not.
    bool has_answered;
    int unanswered;
    Err silence;
} Registers;

void registers_open(Registers *r, Ddc *ddc);
void registers_close(Registers *r);

// Asks the monitor.
bool register_read(Registers *r, u8 code, Vcp *out, Err *err);
// Asks the monitor at most once a round, however many settings share the code, and repeats an error
// as well. When the first codes of a round get no answer at all, the monitor is asked for no more
// in that round: every one of them takes a third of a second, and there are about sixty.
bool register_look(Registers *r, u8 code, Vcp *out, Err *err);
void registers_new_round(Registers *r);
// Without asking: the last value, if nothing has happened since that may have changed it.
bool register_known(const Registers *r, u8 code, Vcp *out);

bool register_write(Registers *r, u8 code, u16 value, Err *err);
// What it is now, without asking.
void register_remember(Registers *r, u8 code, Vcp value);
void register_forget(Registers *r, u8 code);
void registers_forget_all(Registers *r);
// It probably still holds, but register_look() asks again, also in this round.
void register_doubt(Registers *r, u8 code);
