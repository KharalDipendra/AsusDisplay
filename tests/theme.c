// Text, buttons and switches that can be read, in every palette.
#include "check.h"
#include "ui/theme.h"
#include <math.h>

// ---- contrast (WCAG 2.1)

typedef struct {
    double red, green, blue;
} Light;

static Light channels(Color c) {
    return (Light){c >> 16 & 255, c >> 8 & 255, c & 255};
}
static double blend(double over, double under, double alpha) {
    return over * alpha + under * (1 - alpha);
}
static Light on_top(Color over, Color under) {
    Light a = channels(over), b = channels(under);
    double alpha = (over >> 24) / 255.0;
    return (Light){blend(a.red, b.red, alpha), blend(a.green, b.green, alpha),
                   blend(a.blue, b.blue, alpha)};
}
static double linear(double value) {
    double v = value / 255;
    return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}
static double luminance(Light c) {
    return 0.2126 * linear(c.red) + 0.7152 * linear(c.green) + 0.0722 * linear(c.blue);
}
static double contrast(Color a, Light b) {
    double x = luminance(channels(a)), y = luminance(b);
    return (MAX(x, y) + 0.05) / (MIN(x, y) + 0.05);
}

static bool is_readable(Color text, Light ground) {
    return contrast(text, ground) >= 4.5;
}
static bool is_visible(Color part, Light ground) {
    return contrast(part, ground) >= 3;
}

static void test_palette(const Palette *p) {
    const Color texts[] = {p->text, p->subtle, p->muted, p->accent, p->foam, p->gold, p->love};
    const Color grounds[] = {p->base, p->surface, p->overlay};
    for (size_t i = 0; i < COUNT(texts); i++) {
        for (size_t g = 0; g < COUNT(grounds); g++)
            CHECK(is_readable(texts[i], channels(grounds[g])));
    }
    // Buttons, below the mouse and not. They are on windows and cards.
    for (size_t g = 0; g < 2; g++) {
        CHECK(is_readable(p->accent, on_top(p->accent_soft, grounds[g])));
        CHECK(is_readable(p->accent, on_top(p->accent_hover, grounds[g])));
        CHECK(is_readable(p->love, on_top(p->love_soft, grounds[g])));
        CHECK(is_readable(p->love, on_top(p->love_hover, grounds[g])));
        CHECK(is_visible(p->border_control, channels(grounds[g])));
    }
    // A switch that is on, and one that is off.
    CHECK(is_readable(p->base, channels(p->accent)));
    CHECK(is_visible(p->text, channels(p->border_control)));
}

int main(void) {
    for (int i = 0; i < PALETTE_COUNT; i++) {
        int before = failures;
        test_palette(palette_named((PaletteName)i));
        if (failures > before) printf("in palette %d\n", i);
    }
    return failures != 0;
}
