#include "utf8.h"
#include "buf.h"
#include "text.h"

// Every byte of a character but its first.
static bool continues_character(u8 byte) {
    return (byte & 0xC0) == 0x80;
}

// How many bytes a character has that begins with this byte, or 0 if none does.
static int length_from_first(u8 first) {
    if (first < 0x80) return 1;
    if (first < 0xC2) return 0;
    if (first < 0xE0) return 2;
    if (first < 0xF0) return 3;
    return first < 0xF5 ? 4 : 0;
}

// The character of two or more bytes at `s`, or 0 if there is none.
static u32 read_character(const u8 *s, int len) {
    static const u32 SMALLEST[] = {[2] = 0x80, [3] = 0x800, [4] = 0x10000};
    if (!len) return 0;
    u32 character = s[0] & (0x7Fu >> len);
    for (int i = 1; i < len; i++) {
        if (!continues_character(s[i])) return 0;
        character = character << 6 | (s[i] & 0x3F);
    }
    // More bytes than needed, half of a UTF-16 pair, or beyond the last character there is.
    if (character < SMALLEST[len] || character > 0x10FFFF) return 0;
    if (character >= 0xD800 && character < 0xE000) return 0;
    return character;
}

u32 utf8_next(const char **s) {
    const u8 *bytes = (const u8 *)*s;
    if (!bytes[0]) return 0;
    if (bytes[0] < 0x80) {
        *s += 1;
        return bytes[0];
    }
    int len = length_from_first(bytes[0]);
    u32 character = read_character(bytes, len);
    *s += character ? len : 1;
    return character ? character : UTF8_REPLACEMENT;
}

int utf8_put(char out[4], u32 character) {
    if (character < 0x80) {
        out[0] = (char)character;
        return 1;
    }
    int len = character < 0x800 ? 2 : character < 0x10000 ? 3 : 4;
    for (int i = len - 1; i > 0; i--) {
        out[i] = (char)(0x80 | (character & 0x3F));
        character >>= 6;
    }
    // The first byte starts with as many ones as the character has bytes.
    out[0] = (char)(0xF00u >> len | character);
    return len;
}

size_t utf8_len(const char *s) {
    size_t n = 0;
    for (; *s; s++)
        n += !continues_character((u8)*s);
    return n;
}

size_t utf8_cut(const char *s, size_t max) {
    size_t n = max;
    while (n && max - n < 3 && continues_character((u8)s[n]))
        n--;
    // If there is still no first byte, this was not UTF-8 to begin with.
    return continues_character((u8)s[n]) ? max : n;
}

bool utf8_valid(const Bytes *text) {
    const char *s = (const char *)text->ptr;
    while (*s) {
        const char *start = s;
        // A real U+FFFD is three bytes long.
        if (utf8_next(&s) == UTF8_REPLACEMENT && s - start == 1) return false;
    }
    return s == (const char *)text->ptr + text->len;
}

char *utf8_clean(Arena *a, const u8 *bytes, size_t n) {
    const char *s = str_dupn(a, (const char *)bytes, n);
    Buf clean = {.arena = a};
    for (u32 character; (character = utf8_next(&s));) {
        char encoded[4];
        buf_putn(&clean, encoded, (size_t)utf8_put(encoded, character));
    }
    return buf_str(&clean);
}
