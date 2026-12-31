// The page names in the twelve languages.
#include "check.h"
#include "app/words.h"
#include <string.h>

int main(void) {
    for (int l = 0; l < LANGUAGE_COUNT; l++) {
        int translated = 0;
        for (int w = 0; w < WORD_COUNT; w++) {
            const char *text = word_in((Language)l, (Word)w);
            CHECK(!str_empty(text));
            // One that fills its place in the table has no end and runs on into the next.
            CHECK(strlen(text) < 25);
            translated += !str_eq(text, word_in(LANGUAGE_EN, (Word)w));
        }
        // Some names are the same in every language.
        CHECK(l == LANGUAGE_EN || translated * 10 >= WORD_COUNT * 7);
    }
    CHECK_TEXT(word_in(LANGUAGE_JA, WORD_PICTURE), "映像");
    CHECK_TEXT(word_in(LANGUAGE_ZH_CN, WORD_PREFERENCES), "设置");
    return failures != 0;
}
