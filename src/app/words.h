// The app's 12 languages. They cover the page names; everything else on the pages is English.
#pragma once
#include "base/types.h"

// The order of the language menu. The ids are what settings.json holds and also what the monitor's
// own menu calls them (VCP 0xCC).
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

typedef enum {
    TR_PICTURE,
    TR_COLOR,
    TR_GAMING,
    TR_OLED,
    TR_SPATIAL,
    TR_INPUTS,
    TR_HOTKEYS,
    TR_SYSTEM,
    TR_LIGHTBAR,
    TR_PROART,
    TR_ZENSCREEN,
    TR_PROFILES,
    TR_SETTINGS,
    TR_COUNT
} TextKey;

const char *tr(Language l, TextKey key);
const char *language_id(Language l);    // "en", "pt-pt", "zh-cn", ...
const char *language_label(Language l); // its own name, such as "Deutsch"
bool language_from_id(const char *id, Language *out);
bool language_from_osd(const char *choice,
                       Language *out); // the name of a choice of the monitor's language setting
