#include "edit.h"
#include "base/buf.h"
#include "base/number.h"
#include "base/text.h"

bool edit_is_allowed(const Setting *s, bool force, Err *err) {
    const char *key = setting_key(s->id);
    if (s->kind == INFO) return fail(err, "%s is read-only", key);
    if (s->flags & ASKS_FIRST && !force)
        return fail(err, "%s: %s Use --force to do it anyway.", key, s->note);
    return true;
}

static bool parse_slider(const Setting *s, const char *text, Edit *out, Err *err) {
    int sign = *text == '+' ? 1 : *text == '-' ? -1 : 0;
    i64 number;
    if (!parse_number(text + (sign != 0), &number) || (sign && number < 0))
        return fail(err, "%s needs a number, got '%s'", setting_key(s->id), text);
    // Far outside of any slider is as good as the exact number.
    number = CLAMP(number, -0x10000, 0x10000);
    out->kind = sign ? EDIT_STEP : EDIT_SET;
    out->amount = (i32)(sign ? sign * number : number);
    return true;
}

static bool parse_switch(const Setting *s, const char *text, Edit *out, Err *err) {
    bool on = false;
    if (str_eqi(text, "toggle"))
        out->kind = EDIT_FLIP;
    else if (!parse_bool(text, &on))
        return fail(err, "%s takes on, off or toggle", setting_key(s->id));
    out->amount = on;
    return true;
}

// Besides the names, the number that the monitor would be sent, or the setting's own part of it.
static bool parse_choice_number(const Setting *s, const char *text, i32 *out) {
    i64 number;
    if (!parse_number(text, &number) || number < 0 || number > 0xFFFF) return false;
    bool is_own_part = s->mask == 0xFF00 && number <= 0xFF;
    u16 raw = is_own_part ? setting_raw(s, (u16)number) : (u16)number;
    if (raw & ~s->mask) return false;
    *out = setting_value(s, raw);
    return true;
}
static bool parse_choice(const Setting *s, const char *text, Edit *out, Err *err) {
    const Choice *named = choice_named(s, text);
    if (named) {
        out->amount = named->value;
        return true;
    }
    if (parse_choice_number(s, text, &out->amount)) return true;
    Arena t = {0};
    Buf names = {.arena = &t};
    for (size_t i = 0; i < s->choice_count; i++)
        buf_fmt(&names, "%s%s", i ? ", " : "", s->choices[i].name);
    fail(err, "%s takes one of: %s", setting_key(s->id), buf_str(&names));
    arena_release(&t);
    return false;
}

bool edit_parse(const Setting *s, const char *text, bool force, Edit *out, Err *err) {
    *out = (Edit){.id = s->id, .kind = EDIT_SET, .force = force};
    if (!edit_is_allowed(s, force, err)) return false;
    Arena t = {0};
    text = str_trim(&t, text);
    bool ok = s->kind == SLIDER   ? parse_slider(s, text, out, err)
              : s->kind == SWITCH ? parse_switch(s, text, out, err)
                                  : parse_choice(s, text, out, err);
    arena_release(&t);
    return ok;
}

bool edit_slider_value(Edit edit, u16 now, u16 max, u16 *out, Err *err) {
    if (edit.kind == EDIT_STEP) {
        *out = (u16)CLAMP(now + edit.amount, 0, max);
        return true;
    }
    if (edit.amount < 0 || edit.amount > max)
        return fail(err, "%s goes from 0 to %u", setting_key(edit.id), max);
    *out = (u16)edit.amount;
    return true;
}
