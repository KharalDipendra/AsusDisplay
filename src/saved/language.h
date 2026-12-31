// The languages of the app: their ids in settings.json and their own names. The words themselves
// are the app's.
#pragma once
#include "base/types.h"

typedef enum {
    LANGUAGE_EN,
    LANGUAGE_FR,
    LANGUAGE_DE,
    LANGUAGE_ES,
    LANGUAGE_IT,
    LANGUAGE_PT,
    LANGUAGE_RU,
    LANGUAGE_PL,
    LANGUAGE_JA,
    LANGUAGE_ZH_CN,
    LANGUAGE_ZH_TW,
    LANGUAGE_KO,
    LANGUAGE_COUNT
} Language;

const char *language_id(Language l);    // "en", "pt-pt", "zh-cn"
const char *language_label(Language l); // "Deutsch"
bool language_from_id(const char *id, Language *out);
