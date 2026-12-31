#include "registers.h"
#include "base/text.h"

void registers_open(Registers *r, Ddc *ddc) {
    *r = (Registers){.ddc = ddc};
}
void registers_close(Registers *r) {
    ddc_close(r->ddc);
    arena_release(&r->errors);
}

static void note_silence(Registers *r, const Err *reason) {
    r->unanswered++;
    r->silence = *reason;
}

// A message gets lost at times, but not the first three in a row.
static bool is_silent(const Registers *r) {
    enum { ENOUGH = 3 };
    return !r->has_answered && r->unanswered >= ENOUGH;
}

bool register_read(Registers *r, u8 code, Vcp *out, Err *err) {
    Err reason;
    if (ddc_get(r->ddc, code, out, &reason)) {
        r->has_answered = true;
        register_remember(r, code, *out);
        return true;
    }
    if (ddc_is_silent(r->ddc))
        note_silence(r, &reason);
    else
        r->has_answered = true;
    return fail(err, "%s", reason.msg);
}

bool register_known(const Registers *r, u8 code, Vcp *out) {
    if (!codes_have(&r->known, code)) return false;
    *out = r->last[code];
    return true;
}

bool register_look(Registers *r, u8 code, Vcp *out, Err *err) {
    bool is_fresh = codes_have(&r->asked, code) || codes_have(&r->fixed, code);
    if (is_fresh && register_known(r, code, out)) return true;
    if (!codes_have(&r->asked, code)) {
        Err reason = r->silence;
        codes_add(&r->asked, code);
        if (!is_silent(r) && register_read(r, code, out, &reason)) return true;
        codes_drop(&r->known, code);
        r->error[code] = str_dup(&r->errors, reason.msg);
    }
    return fail(err, "%s", r->error[code]);
}

void registers_new_round(Registers *r) {
    r->asked = (CodeSet){0};
    r->has_answered = false;
    r->unanswered = 0;
    arena_reset(&r->errors);
}

bool register_write(Registers *r, u8 code, u16 value, Err *err) {
    if (!ddc_set(r->ddc, code, value, err)) return false;
    r->has_answered = true;
    Vcp before = {0};
    register_known(r, code, &before);
    register_forget(r, code);
    register_remember(r, code, (Vcp){value, before.max});
    return true;
}

void register_remember(Registers *r, u8 code, Vcp value) {
    r->last[code] = value;
    codes_add(&r->known, code);
}

void register_forget(Registers *r, u8 code) {
    codes_drop(&r->known, code);
    codes_drop(&r->asked, code);
}
void register_doubt(Registers *r, u8 code) {
    codes_drop(&r->asked, code);
}
void registers_forget_all(Registers *r) {
    for (int code = 0; code < 256; code++)
        if (!codes_have(&r->fixed, (u8)code)) register_forget(r, (u8)code);
}
