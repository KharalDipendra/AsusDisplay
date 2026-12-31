// See keymap_words.h.
#include "keymap_words.h"
#include "base/text.h"
#include <stdlib.h>
#include <string.h>

static bool in_word(char c) {
    char upper = (char)to_upper(c);
    return is_digit(c) || (upper >= 'A' && upper <= 'Z') || c == '_' || c == '-';
}

static const char *skip_blanks(const char *p) {
    for (;;) {
        p += strspn(p, " \t\r\n");
        if (p[0] != '#' && (p[0] != '/' || p[1] != '/')) return p;
        p += strcspn(p, "\n");
    }
}

// Something between a sign and the next `closing` one, which may be missing.
static void take_enclosed(Words *w, TokenKind kind, char closing) {
    const char *inside = w->rest + 1;
    const char *end = strchr(inside, closing);
    if (!end) end = inside + strlen(inside);
    w->token = (Token){kind, inside, (size_t)(end - inside)};
    w->rest = *end ? end + 1 : end;
}

void next_token(Words *w) {
    const char *p = w->rest = skip_blanks(w->rest);
    if (*p == '"') return take_enclosed(w, TOKEN_STRING, '"');
    if (*p == '<') return take_enclosed(w, TOKEN_KEY, '>');
    w->token = (Token){TOKEN_SIGN, p, 1};
    if (!*p) w->token = (Token){TOKEN_END, p, 0};
    if (in_word(*p)) {
        w->token.kind = TOKEN_WORD;
        while (in_word(p[w->token.len]))
            w->token.len++;
    }
    w->rest += w->token.len;
}

Words words_of(const char *text) {
    Words w = {.rest = text};
    next_token(&w);
    return w;
}

bool token_is(const Token *t, const char *s) {
    return t->len == strlen(s) && !memcmp(t->at, s, t->len);
}

void copy_token(char *out, size_t size, const Token *t) {
    size_t len = MIN(t->len, size - 1);
    memcpy(out, t->at, len);
    out[len] = 0;
}

bool at_end(const Words *w) {
    return w->token.kind == TOKEN_END;
}

static bool at_word(const Words *w, const char *s) {
    return w->token.kind == TOKEN_WORD && token_is(&w->token, s);
}

bool at_sign(const Words *w, char c) {
    return w->token.kind == TOKEN_SIGN && w->token.at[0] == c;
}

bool accept_word(Words *w, const char *s) {
    if (!at_word(w, s)) return false;
    next_token(w);
    return true;
}

bool accept_sign(Words *w, char c) {
    if (!at_sign(w, c)) return false;
    next_token(w);
    return true;
}

int number_here(const Words *w) {
    enum { LARGEST = 0xFFFFFF };
    if (w->token.kind != TOKEN_WORD || !is_digit(w->token.at[0])) return -1;
    unsigned long value = strtoul(w->token.at, NULL, 0);
    return value > LARGEST ? -1 : (int)value;
}

void skip_statement(Words *w) {
    for (int depth = 0; !at_end(w) && (depth || !at_sign(w, '}')); next_token(w)) {
        if (!depth && accept_sign(w, ';')) return;
        depth += at_sign(w, '{') - at_sign(w, '}');
    }
}
