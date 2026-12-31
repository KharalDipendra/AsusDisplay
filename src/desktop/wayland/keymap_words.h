// Takes the text of a keyboard layout apart into words, strings, key names and signs.
#pragma once
#include "base/types.h"

typedef enum {
    TOKEN_END,
    // Letters, digits, _ and -; numbers too.
    TOKEN_WORD,
    // Without its quotes.
    TOKEN_STRING,
    // The name of a key, without its angle brackets.
    TOKEN_KEY,
    // Any other character.
    TOKEN_SIGN,
} TokenKind;
// Points into the text.
typedef struct {
    TokenKind kind;
    const char *at;
    size_t len;
} Token;

typedef struct {
    // Behind the token.
    const char *rest;
    // The one that is being looked at.
    Token token;
} Words;

Words words_of(const char *text);
void next_token(Words *w);
bool token_is(const Token *t, const char *s);
// Cuts what does not fit.
void copy_token(char *out, size_t size, const Token *t);

bool at_end(const Words *w);
bool at_word(const Words *w, const char *s);
bool at_sign(const Words *w, char c);
// Goes past it if it is there.
bool accept_word(Words *w, const char *s);
bool accept_sign(Words *w, char c);
// Decimal or 0x; -1 for anything else.
int number_here(const Words *w);
// Past the end of a statement, or up to the end of the block in braces that it is in.
void skip_statement(Words *w);
