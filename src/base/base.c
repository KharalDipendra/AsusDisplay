// Portable half of base.h: arena, text, numbers, buffered output. The operating-system half is in
// os_linux.c and os_windows.c.
#include "base.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// ---- arena

struct ArenaBlock {
    ArenaBlock *next;
    size_t used, cap;
    size_t pad;
}; // 32 bytes keeps the data 16-byte aligned
#define BLOCK_DATA(b) ((u8 *)((b) + 1))
enum { BLOCK_SIZE = 64 * 1024 - sizeof(ArenaBlock) };

void *arena_alloc(Arena *a, size_t size) {
    size = (size + 15) & ~(size_t)15;
    ArenaBlock *b = a->head;
    if (!b || b->cap - b->used < size) {
        size_t cap = MAX(size, (size_t)BLOCK_SIZE);
        b = malloc(sizeof *b + cap);
        if (!b) {
            fputs("asusdisplay: out of memory\n", stderr);
            abort();
        }
        *b = (ArenaBlock){.next = a->head, .cap = cap};
        a->head = b;
    }
    void *p = BLOCK_DATA(b) + b->used;
    b->used += size;
    return memset(p, 0, size);
}

ArenaMark arena_mark(const Arena *a) {
    return (ArenaMark){a->head, a->head ? a->head->used : 0};
}

void arena_rewind(Arena *a, ArenaMark mark) {
    while (a->head && a->head != mark.block) {
        ArenaBlock *next = a->head->next;
        free(a->head);
        a->head = next;
    }
    if (a->head) a->head->used = mark.used;
}

void arena_reset(Arena *a) {
    if (!a->head) return;
    ArenaBlock *last = a->head;
    while (last->next)
        last = last->next;
    arena_rewind(a, (ArenaMark){last, 0});
}

void arena_release(Arena *a) {
    arena_rewind(a, (ArenaMark){0});
}

// ---- errors

bool fail(Err *err, const char *fmt, ...) {
    if (err) {
        va_list args;
        va_start(args, fmt);
        char text[sizeof err->msg * 2];
        vsnprintf(text, sizeof text, fmt,
                  args); // via a second buffer: an argument may be err->msg itself
        va_end(args);
        copy_text(err->msg, sizeof err->msg, text);
    }
    return false;
}

bool fail_context(Err *err, const char *fmt, ...) {
    if (!err) return false;
    va_list args;
    va_start(args, fmt);
    char context[256];
    vsnprintf(context, sizeof context, fmt, args);
    va_end(args);
    return fail(err, "%s: %s", context, err->msg);
}

// ---- text

char *str_dupn(Arena *a, const char *s, size_t n) {
    char *p = arena_alloc(a, n + 1);
    memcpy(p, s, n);
    return p;
}
char *str_dup(Arena *a, const char *s) {
    return s ? str_dupn(a, s, strlen(s)) : NULL;
}

char *str_fmt(Arena *a, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    Buf b = {.arena = a};
    buf_vfmt(&b, fmt, args);
    va_end(args);
    return buf_str(&b);
}

char *str_trim(Arena *a, const char *s) {
    while (is_space((u8)*s))
        s++;
    size_t n = strlen(s);
    while (n && is_space((u8)s[n - 1]))
        n--;
    return str_dupn(a, s, n);
}

char *str_lower(Arena *a, const char *s) {
    char *p = str_dup(a, s);
    for (char *c = p; *c; c++)
        *c = (char)to_lower(*c);
    return p;
}

char *str_replace(Arena *a, const char *s, const char *from, const char *to) {
    Buf b = {.arena = a};
    size_t n = strlen(from);
    for (const char *hit; n && (hit = strstr(s, from)); s = hit + n) {
        buf_putn(&b, s, (size_t)(hit - s));
        buf_puts(&b, to);
    }
    buf_puts(&b, s);
    return buf_str(&b);
}

bool str_eq(const char *a, const char *b) {
    return a == b || (a && b && strcmp(a, b) == 0);
}

int str_cmpi(const char *a, const char *b) {
    for (;; a++, b++) {
        int d = to_lower((u8)*a) - to_lower((u8)*b);
        if (d || !*a) return d;
    }
}
bool str_eqi(const char *a, const char *b) {
    return a == b || (a && b && str_cmpi(a, b) == 0);
}

bool str_starts(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}
bool str_startsi(const char *s, const char *prefix) {
    for (; *prefix; s++, prefix++)
        if (to_lower((u8)*s) != to_lower((u8)*prefix)) return false;
    return true;
}
bool str_ends(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && memcmp(s + n - m, suffix, m) == 0;
}
bool str_endsi(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && str_eqi(s + n - m, suffix);
}
const char *str_findi(const char *haystack, const char *needle) {
    if (!*needle) return NULL;
    for (; *haystack; haystack++)
        if (str_startsi(haystack, needle)) return haystack;
    return NULL;
}
bool is_blank(const char *s) {
    if (s)
        for (; *s; s++)
            if (!is_space((u8)*s)) return false;
    return true;
}

bool str_is(const char *s, const char *word) {
    while (is_space((u8)*s))
        s++;
    return str_startsi(s, word) && is_blank(s + strlen(word));
}

static bool is_inside_char(char c) {
    return ((u8)c & 0xC0) == 0x80;
} // any byte of a UTF-8 character but its first
// The longest beginning of `s`, `max` bytes at most, that does not end inside a character.
static size_t whole_chars(const char *s, size_t max) {
    size_t n = max;
    while (n && max - n < 3 && is_inside_char(s[n]))
        n--;
    return is_inside_char(s[n]) ? max : n; // it was not UTF-8 to begin with
}
void copy_text(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap) n = whole_chars(src, cap - 1);
    memmove(dst, src, n);
    dst[n] = 0;
}

u32 utf8_next(const char **p) {
    const u8 *s = (const u8 *)*p;
    u32 c = *s;
    if (!c) return 0;
    if (c < 0x80) {
        *p += 1;
        return c;
    }
    int extra = c >= 0xF0 && c < 0xF5   ? 3
                : c >= 0xE0 && c < 0xF0 ? 2
                : c >= 0xC2 && c < 0xE0 ? 1
                                        : 0;
    u32 cp = c & (0x3Fu >> extra);
    for (int i = 1; i <= extra; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            extra = 0;
            break;
        }
        cp = cp << 6 | (s[i] & 0x3F);
    }
    bool bad = !extra || (extra == 2 && (cp < 0x800 || (cp >= 0xD800 && cp < 0xE000)))
               || (extra == 3 && (cp < 0x10000 || cp > 0x10FFFF));
    if (bad) {
        *p += 1;
        return 0xFFFD;
    }
    *p += extra + 1;
    return cp;
}

int utf8_put(char out[4], u32 cp) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | cp >> 6);
        out[1] = (char)(0x80 | (cp & 63));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | cp >> 12);
        out[1] = (char)(0x80 | (cp >> 6 & 63));
        out[2] = (char)(0x80 | (cp & 63));
        return 3;
    }
    out[0] = (char)(0xF0 | cp >> 18);
    out[1] = (char)(0x80 | (cp >> 12 & 63));
    out[2] = (char)(0x80 | (cp >> 6 & 63));
    out[3] = (char)(0x80 | (cp & 63));
    return 4;
}

size_t utf8_len(const char *s) {
    size_t n = 0;
    for (; *s; s++)
        n += !is_inside_char(*s);
    return n;
}

bool utf8_valid(const Bytes *text) {
    const char *s = (const char *)text->ptr;
    while (*s) {
        const char *start = s;
        if (utf8_next(&s) == 0xFFFD && s - start == 1)
            return false; // a real U+FFFD is three bytes long
    }
    return s == (const char *)text->ptr + text->len;
}

char *utf8_clean(Arena *a, const u8 *bytes, size_t n) {
    const char *p = str_dupn(a, (const char *)bytes, n);
    Buf b = {.arena = a};
    for (u32 cp; (cp = utf8_next(&p));) {
        char c[4];
        buf_putn(&b, c, (size_t)utf8_put(c, cp));
    }
    return buf_str(&b);
}

static void buf_reserve(Buf *b, size_t extra) {
    if (b->cap - b->len > extra) return;
    size_t cap = MAX(b->cap * 2, b->len + extra + 1);
    cap = MAX(cap, (size_t)64);
    char *p = arena_alloc(b->arena, cap);
    if (b->len) memcpy(p, b->ptr, b->len);
    b->ptr = p;
    b->cap = cap;
}
void buf_putn(Buf *b, const void *bytes, size_t n) {
    buf_reserve(b, n);
    memcpy(b->ptr + b->len, bytes, n);
    b->len += n;
    b->ptr[b->len] = 0;
}
void buf_puts(Buf *b, const char *s) {
    buf_putn(b, s, strlen(s));
}
void buf_putc(Buf *b, char c) {
    buf_putn(b, &c, 1);
}
void buf_vfmt(Buf *b, const char *fmt, va_list args) {
    va_list again;
    va_copy(again, args);
    char small[256];
    int n = vsnprintf(small, sizeof small, fmt, args);
    if (n >= 0 && (size_t)n < sizeof small)
        buf_putn(b, small, (size_t)n);
    else if (n > 0) {
        buf_reserve(b, (size_t)n);
        vsnprintf(b->ptr + b->len, (size_t)n + 1, fmt, again);
        b->len += (size_t)n;
    }
    va_end(again);
}
void buf_fmt(Buf *b, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    buf_vfmt(b, fmt, args);
    va_end(args);
}
char *buf_str(Buf *b) {
    if (!b->ptr) buf_reserve(b, 0);
    b->ptr[b->len] = 0;
    return b->ptr;
}

void list_push(StrList *l, const char *s) {
    if (l->len == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 8;
        const char **at = NEW_ARRAY(l->arena, const char *, cap);
        if (l->len) memcpy(at, l->at, l->len * sizeof *at);
        l->at = at;
        l->cap = cap;
    }
    l->at[l->len++] = s;
}
char *list_join(Arena *a, const StrList *l, const char *sep) {
    Buf b = {.arena = a};
    for (size_t i = 0; i < l->len; i++) {
        if (i) buf_puts(&b, sep);
        buf_puts(&b, l->at[i]);
    }
    return buf_str(&b);
}
bool list_has(const StrList *l, const char *s) {
    for (size_t i = 0; i < l->len; i++)
        if (str_eq(l->at[i], s)) return true;
    return false;
}
static int by_text(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}
void list_sort(StrList *l) {
    if (l->len) qsort(l->at, l->len, sizeof *l->at, by_text);
}
StrList str_split(Arena *a, const char *s, char sep) {
    StrList l = {.arena = a};
    for (const char *hit; (hit = strchr(s, sep)); s = hit + 1)
        list_push(&l, str_dupn(a, s, (size_t)(hit - s)));
    list_push(&l, str_dup(a, s));
    return l;
}

// ---- numbers

bool parse_number(const char *s, i64 *out) {
    while (is_space((u8)*s))
        s++;
    bool hex = s[0] == '0' && (s[1] == 'x' || s[1] == 'X'), negative = !hex && *s == '-';
    s += hex ? 2 : negative;
    u64 value = 0, limit = negative ? (u64)1 << 63 : INT64_MAX, base = hex ? 16 : 10;
    bool any = false;
    for (;; s++) {
        int d = hex ? hex_digit((u8)*s) : is_digit((u8)*s) ? *s - '0' : -1;
        if (d < 0) break;
        if (value > (limit - (u64)d) / base) return false;
        value = value * base + (u64)d;
        any = true;
    }
    if (!any || !is_blank(s)) return false;
    *out = negative ? (i64)(0 - value) : (i64)value;
    return true;
}

bool parse_bool(const char *s, bool *out) {
    static const char *const on[] = {"on", "1", "true", "yes"}, *const off[] = {"off", "0", "false",
                                                                                "no"};
    for (size_t i = 0; i < COUNT(on); i++) {
        if (str_is(s, on[i])) return *out = true, true;
        if (str_is(s, off[i])) return *out = false, true;
    }
    return false;
}

double read_double(const char *s, char **end) {
    static const double TENS[] = {1e0, 1e1, 1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
                                  1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15};
    const char *c = s + (*s == '-');
    u64 digits = 0;
    size_t count = 0, decimals = 0;
    for (; is_digit((u8)*c) && count < COUNT(TENS); c++, count++)
        digits = digits * 10 + (u64)(*c - '0');
    if (count && c[0] == '.' && is_digit((u8)c[1])) {
        for (c++; is_digit((u8)*c) && count < COUNT(TENS); c++, count++, decimals++)
            digits = digits * 10 + (u64)(*c - '0');
    }
    bool goes_on = is_digit((u8)*c) || *c == '.'
                   || (to_lower(*c) >= 'a' && to_lower(*c) <= 'z'); // an exponent, "0x10", ...
    if (!count || count == COUNT(TENS) || goes_on) return strtod(s, end);
    // A double holds 15 digits and these powers of ten exactly, so the division is the only step
    // that rounds.
    double value = (double)digits / TENS[decimals];
    *end = (char *)c;
    return *s == '-' ? -value : value;
}
bool parse_double(const char *s, double *out) {
    // The program never calls setlocale, so strtod always uses a decimal point.
    if (!*s || is_space((u8)*s)) return false;
    char *end;
    double v = read_double(s, &end);
    if (*end) return false;
    *out = v;
    return true;
}

// ---- files

char *read_text(Arena *a, const char *path) {
    Bytes b;
    return read_bytes(a, path, &b, NULL) ? (char *)b.ptr : NULL;
}
bool write_text(const char *path, const char *text, Err *err) {
    return write_bytes(path, text, strlen(text), err);
}
char *path_folder(Arena *a, const char *path) {
    size_t len = (size_t)(path_name(path) - path);
    return str_dupn(a, path, len > 1 ? len - 1 : len);
}

// ---- output

static struct {
    char data[1 << 16];
    size_t len;
    bool closed;
} g_out;

bool out_flush(void) {
    if (g_out.len && !g_out.closed) g_out.closed = !stream_write(STREAM_OUT, g_out.data, g_out.len);
    g_out.len = 0;
    return !g_out.closed;
}
void out_puts(const char *s) {
    for (size_t n = strlen(s); n;) {
        size_t part = MIN(n, sizeof g_out.data - g_out.len);
        if (part < n)
            part = whole_chars(s, part); // a Windows console gets each piece converted on its own
        memcpy(g_out.data + g_out.len, s, part);
        g_out.len += part;
        s += part;
        n -= part;
        if (n) out_flush();
    }
}
void out_fmt(const char *fmt, ...) {
    va_list args;
    size_t room = sizeof g_out.data - g_out.len;
    va_start(args, fmt);
    int n = vsnprintf(g_out.data + g_out.len, room, fmt, args);
    va_end(args);
    if (n >= 0 && (size_t)n < room) {
        g_out.len += (size_t)n;
        return;
    }
    Arena t = {0};
    Buf b = {.arena = &t};
    va_start(args, fmt);
    buf_vfmt(&b, fmt, args);
    va_end(args);
    out_puts(buf_str(&b));
    arena_release(&t);
}
void err_fmt(const char *fmt, ...) {
    Arena t = {0};
    Buf b = {.arena = &t};
    va_list args;
    va_start(args, fmt);
    buf_vfmt(&b, fmt, args);
    va_end(args);
    out_flush();
    stream_write(STREAM_ERR, buf_str(&b), b.len);
    arena_release(&t);
}
