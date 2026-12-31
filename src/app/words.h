// What the pages are called in the app's 12 languages. Everything else in the window is English.
#pragma once
#include "saved/language.h"

typedef enum {
    WORD_PICTURE,
    WORD_COLOR,
    WORD_GAMING,
    WORD_OLED,
    WORD_SPATIAL,
    WORD_INPUTS,
    WORD_SHORTCUTS,
    WORD_SYSTEM,
    WORD_LIGHTBAR,
    WORD_PROART,
    WORD_ZENSCREEN,
    WORD_PROFILES,
    WORD_PREFERENCES,
    WORD_COUNT
} Word;

const char *word_in(Language language, Word word);
