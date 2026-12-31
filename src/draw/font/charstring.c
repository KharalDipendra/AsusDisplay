// Runs charstrings: small programs that push numbers onto a stack and then say what to draw with
// them. Every place is relative to the one before.
#include "cff.h"
#include "sfnt.h"
#include "base/types.h"
#include <math.h>
#include <string.h>

#define MAX_CALL_DEPTH 10
#define MAX_OPERATORS 20000 // in one glyph, before we give up on a damaged font

// "H" is horizontal, "V" vertical and "R" any direction. The names are those of the specification.
enum {
    OP_HSTEM = 1,
    OP_VSTEM = 3,
    OP_VMOVETO = 4,
    OP_RLINETO = 5,
    OP_HLINETO = 6,
    OP_VLINETO = 7,
    OP_RRCURVETO = 8,
    OP_CALLSUBR = 10,
    OP_RETURN = 11,
    OP_ESCAPE = 12,
    OP_ENDCHAR = 14,
    OP_HSTEMHM = 18,
    OP_HINTMASK = 19,
    OP_CNTRMASK = 20,
    OP_RMOVETO = 21,
    OP_HMOVETO = 22,
    OP_VSTEMHM = 23,
    OP_RCURVELINE = 24,
    OP_RLINECURVE = 25,
    OP_VVCURVETO = 26,
    OP_HHCURVETO = 27,
    OP_CALLGSUBR = 29,
    OP_VHCURVETO = 30,
    OP_HVCURVETO = 31,
};
// After OP_ESCAPE.
enum { OP_HFLEX = 34, OP_FLEX = 35, OP_HFLEX1 = 36, OP_FLEX1 = 37 };

enum { FIRST_NUMBER = 32, FIXED_NUMBER = 255 };

typedef struct {
    const Font *font;
    Outline *out;
    u32 local_subrs;
    // Zero above `depth`, so that missing operands count as 0.
    float stack[48];
    int depth;
    float x, y;
    int stem_count;
    int operators_left;
    bool done;
} CharString;

// ---- drawing

static void move_by(CharString *c, float dx, float dy) {
    c->x += dx;
    c->y += dy;
    outline_move(c->out, c->x, c->y);
}

static void line_by(CharString *c, float dx, float dy) {
    c->x += dx;
    c->y += dy;
    outline_line(c->out, c->x, c->y);
}

static void curve_by(CharString *c, float dx1, float dy1, float dx2, float dy2, float dx3,
                     float dy3) {
    float x1 = c->x + dx1, y1 = c->y + dy1, x2 = x1 + dx2, y2 = y1 + dy2;
    c->x = x2 + dx3;
    c->y = y2 + dy3;
    outline_cubic(c->out, x1, y1, x2, y2, c->x, c->y);
}

// ---- operators that draw several things

// Horizontal and vertical lines by turns.
static void alternating_lines(CharString *c, bool horizontal) {
    for (int i = 0; i < c->depth; i++, horizontal = !horizontal) {
        if (horizontal)
            line_by(c, c->stack[i], 0);
        else
            line_by(c, 0, c->stack[i]);
    }
}

// Lines in any direction, from operand `i` on. Returns the first operand after them.
static int any_lines(CharString *c, int i, int count) {
    const float *s = c->stack;
    for (; count > 0 && i + 2 <= c->depth; count--, i += 2)
        line_by(c, s[i], s[i + 1]);
    return i;
}

static int any_curves(CharString *c, int i, int count) {
    const float *s = c->stack;
    for (; count > 0 && i + 6 <= c->depth; count--, i += 6)
        curve_by(c, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]);
    return i;
}

// Curves that start horizontal and end vertical, or the other way round, by turns. The very last
// one may end at an angle.
static void alternating_curves(CharString *c, bool horizontal) {
    const float *s = c->stack;
    for (int i = 0; i + 4 <= c->depth; i += 4, horizontal = !horizontal) {
        float slant = c->depth - i == 5 ? s[i + 4] : 0;
        if (horizontal)
            curve_by(c, s[i], 0, s[i + 1], s[i + 2], slant, s[i + 3]);
        else
            curve_by(c, 0, s[i], s[i + 1], s[i + 2], s[i + 3], slant);
    }
}

// Curves that start and end in the same direction. The very first one may start at an angle.
static void parallel_curves(CharString *c, bool horizontal) {
    const float *s = c->stack;
    int i = c->depth % 2;
    float slant = i ? s[0] : 0;
    for (; i + 4 <= c->depth; i += 4, slant = 0) {
        if (horizontal)
            curve_by(c, s[i], slant, s[i + 1], s[i + 2], s[i + 3], 0);
        else
            curve_by(c, slant, s[i], s[i + 1], s[i + 2], 0, s[i + 3]);
    }
}

// Two shallow curves in a row, of which the simpler forms leave out numbers that follow from the
// others.
static void flex(CharString *c, u32 operator) {
    const float *s = c->stack;
    switch (operator) {
    case OP_HFLEX:
        curve_by(c, s[0], 0, s[1], s[2], s[3], 0);
        curve_by(c, s[4], 0, s[5], -s[2], s[6], 0);
        break;
    case OP_FLEX:
        curve_by(c, s[0], s[1], s[2], s[3], s[4], s[5]);
        curve_by(c, s[6], s[7], s[8], s[9], s[10], s[11]);
        break;
    case OP_HFLEX1:
        curve_by(c, s[0], s[1], s[2], s[3], s[4], 0);
        curve_by(c, s[5], 0, s[6], s[7], s[8], -(s[1] + s[3] + s[7]));
        break;
    case OP_FLEX1: { // ends level with the start in the direction it hardly moves in
        float dx = s[0] + s[2] + s[4] + s[6] + s[8], dy = s[1] + s[3] + s[5] + s[7] + s[9];
        bool horizontal = fabsf(dx) > fabsf(dy);
        curve_by(c, s[0], s[1], s[2], s[3], s[4], s[5]);
        if (horizontal)
            curve_by(c, s[6], s[7], s[8], s[9], s[10], -dy);
        else
            curve_by(c, s[6], s[7], s[8], s[9], -dx, s[10]);
        break;
    }
    default: break;
    }
}

// ---- running

static void clear_stack(CharString *c) {
    memset(c->stack, 0, sizeof c->stack);
    c->depth = 0;
}

static void push(CharString *c, float value) {
    if (c->depth < (int)COUNT(c->stack)) c->stack[c->depth++] = value;
}

// Operand number `i` from the top of the stack.
static float from_top(const CharString *c, int i) {
    return c->depth > i ? c->stack[c->depth - 1 - i] : 0;
}

// `first` is the first byte. Moves `at` past the rest.
static float read_number(const Font *f, u32 first, u64 *at) {
    if (first != FIXED_NUMBER) return (float)cff_integer(f, first, at);
    *at += 4;
    return (float)(i32)read_u32(f, *at - 4) / 65536;
}

static void run(CharString *c, FontTable program, int depth);

// Numbers of subroutines count from the middle of the list, so that short numbers reach far.
static int subr_bias(u32 count) {
    if (count < 1240) return 107;
    return count < 33900 ? 1131 : 32768;
}

static void call(CharString *c, u32 subrs, int depth) {
    if (!c->depth) return;
    int number = (int)c->stack[--c->depth] + subr_bias(cff_index_count(c->font, subrs));
    if (number >= 0) run(c, cff_index_item(c->font, subrs, (u32)number), depth + 1);
}

// Hints for fitting the glyph to the pixels, which we do in a way of our own. They only have to be
// counted, because a mask has one bit for each.
static void count_stems(CharString *c) {
    c->stem_count += c->depth / 2;
}

// Everything that uses up the whole stack. A glyph may put its width in front of the first
// operands, so moves count from the top.
static void draw(CharString *c, u32 operator) {
    int depth = c->depth;
    switch (operator) {
    case OP_HSTEM:
    case OP_VSTEM:
    case OP_HSTEMHM:
    case OP_VSTEMHM: count_stems(c); break;
    case OP_HMOVETO: move_by(c, from_top(c, 0), 0); break;
    case OP_VMOVETO: move_by(c, 0, from_top(c, 0)); break;
    case OP_RMOVETO:
        if (depth >= 2) move_by(c, from_top(c, 1), from_top(c, 0));
        break;
    case OP_HLINETO: alternating_lines(c, true); break;
    case OP_VLINETO: alternating_lines(c, false); break;
    case OP_RLINETO: any_lines(c, 0, depth / 2); break;
    case OP_RRCURVETO: any_curves(c, 0, depth / 6); break;
    case OP_RCURVELINE: any_lines(c, any_curves(c, 0, (depth - 2) / 6), 1); break;
    case OP_RLINECURVE: any_curves(c, any_lines(c, 0, (depth - 6) / 2), 1); break;
    case OP_HVCURVETO: alternating_curves(c, true); break;
    case OP_VHCURVETO: alternating_curves(c, false); break;
    case OP_HHCURVETO: parallel_curves(c, true); break;
    case OP_VVCURVETO: parallel_curves(c, false); break;
    default: break;
    }
}

static void run(CharString *c, FontTable program, int depth) {
    if (depth > MAX_CALL_DEPTH) return;
    const Font *f = c->font;
    u64 at = program.offset, end = program.offset + (u64)program.length;
    while (at < end && !c->done) {
        u32 first = read_u8(f, at++);
        if (first >= FIRST_NUMBER || first == CFF_SHORT_INTEGER) {
            push(c, read_number(f, first, &at));
            continue;
        }
        if (--c->operators_left < 0) {
            c->done = true;
            return;
        }
        switch (first) {
        case OP_CALLSUBR: call(c, c->local_subrs, depth); continue;
        case OP_CALLGSUBR: call(c, f->cff.global_subrs, depth); continue;
        case OP_RETURN: return;
        case OP_ENDCHAR: c->done = true; return;
        case OP_HINTMASK:
        case OP_CNTRMASK:
            count_stems(c); // some may still be on the stack
            at += (u64)(c->stem_count + 7) / 8;
            break;
        case OP_ESCAPE: flex(c, read_u8(f, at++)); break;
        default: draw(c, first); break;
        }
        clear_stack(c);
    }
}

bool cff_outline(const Font *f, u32 glyph, Outline *out) {
    CharString c = {.font = f,
                    .out = out,
                    .local_subrs = cff_glyph_subrs(f, glyph),
                    .operators_left = MAX_OPERATORS};
    run(&c, cff_index_item(f, f->cff.char_strings, glyph), 0);
    return out->count > 1;
}
