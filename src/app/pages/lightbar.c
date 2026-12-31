// The Light Bar page: white light to the front, coloured light on the wall behind the monitor, and
// presets of both.
#include "pages.h"
#include "base/text.h"

enum { WARMEST_KELVIN = 2700, KELVIN_RANGE = 3800 };
// What to come back with when the light was at 0.
enum { BRIGHTNESS_AFTER_0 = 70 };

static void too_much_power_card(Ui *ui) {
    ui_card(ui, "Power Warning");
    ui_row(ui, "USB Over-Power Detected",
           hint_warning("Lower front brightness or switch USB port to prevent throttling."));
    ui_badge(ui, "Throttled", ui_colors(ui)->love);
    ui_end(ui);
    ui_end(ui);
}

// ---- front

static void front_card(Ui *ui, LightbarView *v) {
    static const Option TEMPERATURES[] = {
        {2700, "2700K"}, {3650, "3650K"}, {4600, "4600K"}, {5550, "5550K"}, {6500, "6500K"}};
    const LightbarInfo *bar = v->bar;
    const LightbarZones z = bar->state.zones;
    const u8 lit = z.brightness ? z.brightness : BRIGHTNESS_AFTER_0;
    const char *firmware = bar->state.firmware ? ui_fmt(ui, " · FW %s", bar->state.firmware) : "";
    bool on = z.front_on;
    int level = z.brightness, quick = z.kelvin;
    int warmth = MAX(z.kelvin, WARMEST_KELVIN) - WARMEST_KELVIN;
    ui_card(ui, "Front White Light");
    bool switched = ui_switch_row(ui, "lb-front-power", "Front light power",
                                  hint(ui_fmt(ui, "%zu device(s)%s", bar->count, firmware)), &on,
                                  false);
    bool dimmed = ui_slider_row(ui, "lb-level", "Front brightness", NO_HINT, &level, 100,
                                ui_fmt(ui, "%u%%", z.brightness), false);
    bool warmed = ui_slider_row(ui, "lb-kelvin", "Color temperature", NO_HINT, &warmth,
                                KELVIN_RANGE, ui_fmt(ui, "%u K", z.kelvin), false);
    bool picked = ui_segmented_row(ui, "lb-temp-quick", "Quick temperature", NO_HINT,
                                   OPTIONS(TEMPERATURES), &quick, false);
    ui_end(ui);
    if (switched)
        lightbar_set_front(v, on, on ? lit : z.brightness, z.kelvin);
    else if (dimmed)
        lightbar_set_front(v, level > 0, (u8)level, z.kelvin);
    else if (warmed)
        lightbar_set_front(v, true, lit, (u16)(WARMEST_KELVIN + warmth));
    else if (picked)
        lightbar_set_front(v, true, lit, (u16)quick);
}

// ---- back

static Color color_of(const LightbarZones *z) {
    return 0xff000000 | (u32)z->r << 16 | (u32)z->g << 8 | z->b;
}

static bool swatches_row(Ui *ui, LightbarZones *z, bool lit) {
    static const Color SWATCHES[] = {0xffeb6f92, 0xfff6c177, 0xff9ccfd8, 0xff31748f,
                                     0xffc4a7e7, 0xffebbcba, 0xffffffff};
    const Color shown = color_of(z);
    bool picked = false;
    ui_row(ui, "Swatches", NO_HINT);
    ui_hbox(ui, SPACE_2);
    for (int i = 0; i < (int)COUNT(SWATCHES); i++) {
        const Color color = SWATCHES[i];
        if (!ui_swatch(ui, ui_fmt(ui, "swatch-%d", i), color, lit && shown == color)) continue;
        z->r = (u8)(color >> 16);
        z->g = (u8)(color >> 8);
        z->b = (u8)color;
        picked = true;
    }
    ui_end(ui);
    ui_end(ui);
    return picked;
}

static bool part_of_color_row(Ui *ui, const char *id, const char *label, u8 *part) {
    int value = *part;
    bool moved = ui_slider_row(ui, id, label, NO_HINT, &value, 255, NULL, false);
    *part = (u8)value;
    return moved;
}

static void back_card(Ui *ui, LightbarView *v) {
    static const Option GLOWS[] = {{GLOW_STATIC, "Static"},
                                   {GLOW_BREATH, "Breathing"},
                                   {GLOW_STROBE, "Strobe"},
                                   {GLOW_CYCLE, "Cycle"},
                                   {GLOW_RAINBOW, "Rainbow"}};
    LightbarZones next = v->bar->state.zones;
    const bool lit = next.rgb_on;
    int glow = lit ? (int)next.glow : -1;
    ui_card(ui, "Back Aura RGB Lighting");
    bool switched = ui_switch_row(ui, "lb-rgb-power", "Back Aura RGB power", NO_HINT, &next.rgb_on,
                                  false);
    bool changed = ui_segmented_row(ui, "lb-effect", "Effect", NO_HINT, OPTIONS(GLOWS), &glow,
                                    false);
    changed |= swatches_row(ui, &next, lit);
    changed |= part_of_color_row(ui, "lb-r", "Red", &next.r);
    changed |= part_of_color_row(ui, "lb-g", "Green", &next.g);
    changed |= part_of_color_row(ui, "lb-b", "Blue", &next.b);
    ui_end(ui);
    if (glow >= 0) next.glow = (Glow)glow;
    // Choosing a colour turns it on.
    if (changed) next.rgb_on = true;
    if (changed || switched) lightbar_set_glow(v, next.rgb_on, next.glow, next.r, next.g, next.b);
}

// ---- presets

typedef enum { PRESET_LEFT_ALONE, PRESET_APPLY, PRESET_SAVE, PRESET_RESET } PresetAction;

static PresetAction preset_row(Ui *ui, const LightbarPreset *p, bool is_active) {
    const LightbarZones *z = &p->zones;
    PresetAction action = PRESET_LEFT_ALONE;
    ui_row(ui, p->name,
           hint(ui_fmt(ui, "%sFront: %s (%u%% / %uK) · RGB: %s", is_active ? "Active · " : "",
                       z->front_on ? "On" : "Off", z->brightness, z->kelvin,
                       z->rgb_on ? "On" : "Off")));
    ui_hbox(ui, 6);
    if (ui_button(ui, "lb-p-apply", is_active ? "Applied" : "Apply", BUTTON_PRIMARY, false))
        action = PRESET_APPLY;
    if (ui_button(ui, "lb-p-save", "Save Current", BUTTON_NORMAL, false)) action = PRESET_SAVE;
    if (ui_button(ui, "lb-p-reset", "Reset", BUTTON_NORMAL, false)) action = PRESET_RESET;
    ui_end(ui);
    ui_end(ui);
    return action;
}

static void presets_card(Ui *ui, const LightbarView *v) {
    const LightbarInfo *bar = v->bar;
    PresetAction action = PRESET_LEFT_ALONE;
    const char *name = NULL;
    ui_card(ui, "Presets");
    for (size_t i = 0; i < bar->presets.count; i++) {
        const LightbarPreset *p = &bar->presets.at[i];
        ui_push_index(ui, (int)i);
        PresetAction here = preset_row(ui, p, str_eq(bar->active_preset, p->name));
        ui_pop_index(ui);
        if (here) action = here, name = ui_fmt(ui, "%s", p->name);
    }
    ui_end(ui);
    switch (action) {
    case PRESET_LEFT_ALONE: break;
    case PRESET_APPLY: lightbar_apply_preset(v, name); break;
    case PRESET_SAVE: lightbar_save_preset(v, name); break;
    case PRESET_RESET: lightbar_reset_preset(v, name); break;
    }
}

void lightbar_page(Ui *ui, LightbarView *v, LightbarDraft *draft) {
    if (!v->bar) return;
    if (v->bar->state.overpower) too_much_power_card(ui);
    front_card(ui, v);
    back_card(ui, v);
    presets_card(ui, v);
    lightbar_rules_card(ui, v, draft);
}
