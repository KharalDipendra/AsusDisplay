// Colours that can be read, and names that survive being stored.
#include "../src/gui/i18n.h"
#include "../src/gui/theme.h"
#include <math.h>
#include <stdio.h>

static int failures;
static void check(bool ok, const char *theme, const char *what) {
    if (ok) return;
    printf("FAIL %s: %s\n", theme, what);
    failures++;
}

// ---------------------------------------------------------------- contrast (WCAG 2.1)

typedef struct { double red, green, blue; } Light;

static Light channels(Color c) { return (Light){c >> 16 & 255, c >> 8 & 255, c & 255}; }
static double blend(double over, double under, double alpha) { return over * alpha + under * (1 - alpha); }
static Light on_top(Color over, Color under) {
    Light a = channels(over), b = channels(under);
    double alpha = (over >> 24) / 255.0;
    return (Light){blend(a.red, b.red, alpha), blend(a.green, b.green, alpha), blend(a.blue, b.blue, alpha)};
}
static double linear(double value) {
    double v = value / 255;
    return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}
static double luminance(Light c) { return 0.2126 * linear(c.red) + 0.7152 * linear(c.green) + 0.0722 * linear(c.blue); }
static double contrast(Color a, Light b) {
    double x = luminance(channels(a)), y = luminance(b);
    return (MAX(x, y) + 0.05) / (MIN(x, y) + 0.05);
}

static void test_contrast(Theme t) {
    theme_apply(t, LINE_UNKNOWN);
    const Palette *p = palette;
    const char *name = theme_id(t);
    const Color texts[] = {p->text, p->subtle, p->muted, p->accent, p->foam, p->gold, p->love}, grounds[] = {p->base,
                                                                                                             p->surface, p->overlay};
    for (size_t i = 0; i < COUNT(texts); i++) {
        for (size_t g = 0; g < COUNT(grounds); g++) check(contrast(texts[i], channels(grounds[g])) >= 4.5, name,
                                                          "text on its background");
    }
    for (size_t g = 0; g < 2; g++) {
        check(contrast(p->accent, on_top(p->accent_soft, grounds[g])) >= 4.5, name, "primary button");
        check(contrast(p->accent, on_top(p->accent_hover, grounds[g])) >= 4.5, name, "primary button below the mouse");
        check(contrast(p->love, on_top(p->love_soft, grounds[g])) >= 4.5, name, "danger button");
        check(contrast(p->love, on_top(p->love_hover, grounds[g])) >= 4.5, name, "danger button below the mouse");
        check(contrast(p->border_control, channels(grounds[g])) >= 3, name, "borders of controls");
    }
    check(contrast(p->base, channels(p->accent)) >= 4.5, name, "a switch that is on");
    check(contrast(p->text, channels(p->border_control)) >= 3, name, "a switch that is off");
}

// ---------------------------------------------------------------- names

static void test_themes(void) {
    Theme t;
    for (int i = 0; i < THEME_COUNT; i++) {
        check(theme_parse(theme_id((Theme)i), &t) && t == (Theme)i && *theme_label((Theme)i), theme_id((Theme)i), "id there and back");
    }
    check(theme_parse(" Pro-Art ", &t) && t == THEME_PROART, "names", "the older pro-art");
    check(theme_parse("dawn", &t) && t == THEME_ROSE_PINE_LIGHT, "names", "the older dawn");
    check(!theme_parse("nonsense", &t) && t == THEME_ROSE_PINE, "names", "an unknown theme");
    check(!theme_parse(NULL, &t), "names", "no theme");

    static const struct { ProductLine line; Theme same_as; } automatic[] = {
        {LINE_GAMING, THEME_ROG}, {LINE_PROART, THEME_PROART}, {LINE_MAINSTREAM, THEME_STANDARD}, {LINE_UNKNOWN, THEME_STANDARD},
    };
    for (size_t i = 0; i < COUNT(automatic); i++) {
        theme_apply(THEME_AUTO, automatic[i].line);
        const Palette *chosen = palette;
        theme_apply(automatic[i].same_as, LINE_UNKNOWN);
        check(chosen == palette, "auto", "follows the kind of monitor");
    }
    TextRendering r;
    for (int i = 0; i < TEXT_RENDERING_COUNT; i++) {
        check(text_rendering_parse(text_rendering_id((TextRendering)i), &r) && r == (TextRendering)i, "text rendering",
              "id there and back");
    }
}

static void test_languages(void) {
    Language found;
    for (int i = 0; i < LANGUAGE_COUNT; i++) {
        Language l = (Language)i;
        const char *id = language_id(l);
        check(language_parse(id) == l && language_from_osd(id, &found) && found == l && *language_label(l), id, "id there and back");
        int translated = 0;
        for (int key = 0; key < TR_COUNT; key++) {
            check(!str_empty(tr(l, (TextKey)key)), id, "a missing text");
            translated += !str_eq(tr(l, (TextKey)key), tr(LANGUAGE_EN, (TextKey)key));
        }
        check(l == LANGUAGE_EN || translated * 10 >= TR_COUNT * 7, id, "too little is translated");
    }
    check(language_parse("pt") == LANGUAGE_PT && language_parse("JP") == LANGUAGE_JA && language_parse("xx") == LANGUAGE_EN,
          "names", "short codes");
    check(language_from_osd("pt-br", &found) && found == LANGUAGE_PT && !language_from_osd("unknown", &found), "names",
          "the monitor's codes");
    check(str_eq(tr(LANGUAGE_JA, TR_PICTURE), "映像") && str_eq(tr(LANGUAGE_ZH_CN, TR_SETTINGS), "设置"), "texts", "in the right place");
}

int main(void) {
    for (int i = 0; i < THEME_AUTO; i++) test_contrast((Theme)i);
    test_themes();
    test_languages();
    if (!failures) printf("theme: all passed\n");
    return failures != 0;
}
