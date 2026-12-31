#include "language.h"
#include "base/text.h"

static const struct {
    const char *id, *label;
} LANGUAGES[LANGUAGE_COUNT] = {
    [LANGUAGE_EN] = {"en", "English"},        [LANGUAGE_FR] = {"fr", "Français"},
    [LANGUAGE_DE] = {"de", "Deutsch"},        [LANGUAGE_ES] = {"es", "Español"},
    [LANGUAGE_IT] = {"it", "Italiano"},       [LANGUAGE_PT] = {"pt-pt", "Português"},
    [LANGUAGE_RU] = {"ru", "Русский"},        [LANGUAGE_PL] = {"pl", "Polski"},
    [LANGUAGE_JA] = {"ja", "日本語"},         [LANGUAGE_ZH_CN] = {"zh-cn", "简体中文"},
    [LANGUAGE_ZH_TW] = {"zh-tw", "繁體中文"}, [LANGUAGE_KO] = {"ko", "한국어"},
};

const char *language_id(Language l) {
    return LANGUAGES[l].id;
}
const char *language_label(Language l) {
    return LANGUAGES[l].label;
}
bool language_from_id(const char *id, Language *out) {
    for (int i = 0; i < LANGUAGE_COUNT; i++) {
        if (!str_eq(id, LANGUAGES[i].id)) continue;
        *out = (Language)i;
        return true;
    }
    return false;
}
