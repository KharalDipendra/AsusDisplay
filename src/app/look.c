#include "look.h"
#include "desktop/overlay.h"

static PaletteName palette_of(ProductLine line) {
    switch (line) {
    case LINE_GAMING: return PALETTE_ROG;
    case LINE_PROART: return PALETTE_PROART;
    default: return PALETTE_STANDARD;
    }
}

PaletteName palette_for(Theme theme, const MonitorView *active) {
    switch (theme) {
    case THEME_ROSE_PINE: return PALETTE_ROSE_PINE;
    case THEME_ROSE_PINE_LIGHT: return PALETTE_ROSE_PINE_LIGHT;
    case THEME_ROG: return PALETTE_ROG;
    case THEME_STANDARD: return PALETTE_STANDARD;
    case THEME_PROART: return PALETTE_PROART;
    case THEME_AUTO:
    case THEME_COUNT: break;
    }
    return active ? palette_of(active->info.model.line) : PALETTE_STANDARD;
}

static Rect free_part(const OsDisplay *display) {
    const ScreenRect *s = &display->work_area;
    return (Rect){s->x, s->y, s->w, s->h};
}

Rect screen_to_darken(const ComputerView *computer, const MonitorView *active) {
    if (!active || !active->info.model.is_oled) return (Rect){0};
    const OsDisplay *display = computer_display(computer, &active->info);
    return display ? free_part(display) : (Rect){0};
}

void number_the_screens(const ComputerView *computer, PaletteName palette) {
    const Palette *p = palette_named(palette);
    const BadgeColors colors = {p->surface, p->accent, p->text};
    for (size_t i = 0; i < computer->info.display_count; i++)
        overlay_identify(free_part(&computer->info.displays[i]), (int)i + 1, colors);
}
