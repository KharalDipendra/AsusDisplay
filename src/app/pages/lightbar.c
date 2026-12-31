// The ROG light bar: white light to the front, coloured light on the wall behind the monitor,
// presets and when to switch them.
#include "pages.h"
#include "base/text.h"
#include <stdlib.h>

enum { WARMEST = 2700, KELVIN_RANGE = 3800 };
enum { BRIGHTNESS_AFTER_0 = 70 }; // what to come back with

static struct {
    TextField process;
    char preset[128];
} form;

// ---- front

static void front_card(App *a, const LightbarView *bar) {
    static const Option temperatures[] = {{"2700", "2700K"},
                                          {"3650", "3650K"},
                                          {"4600", "4600K"},
                                          {"5550", "5550K"},
                                          {"6500", "6500K"}};
    const LightbarZones *z = &bar->state.zones;
    u8 lit = z->brightness ? z->brightness : BRIGHTNESS_AFTER_0;
    const char *firmware = bar->state.firmware ? ui_fmt(" · FW %s", bar->state.firmware) : "";
    ui_card("Front White Light");
    bool power = ui_switch_row("lb-front-power", "Front light power",
                               hint(ui_fmt("%zu device(s)%s", bar->count, firmware)), z->front_on,
                               false);
    int level = ui_slider_row("lb-level", "Front brightness", NO_HINT, z->brightness, 100,
                              ui_fmt("%u%%", z->brightness), false);
    int kelvin = ui_slider_row("lb-kelvin", "Color temperature", NO_HINT,
                               MAX(z->kelvin, WARMEST) - WARMEST, KELVIN_RANGE,
                               ui_fmt("%u K", z->kelvin), false);
    int quick = ui_segmented_row("lb-temp-quick", "Quick temperature", NO_HINT, temperatures,
                                 COUNT(temperatures), ui_fmt("%u", z->kelvin), false);
    ui_end();
    if (power)
        app_lightbar_front(a, !z->front_on, z->front_on ? z->brightness : lit, z->kelvin);
    else if (level >= 0)
        app_lightbar_front(a, level > 0, (u8)level, z->kelvin);
    else if (kelvin >= 0)
        app_lightbar_front(a, true, lit, (u16)(WARMEST + kelvin));
    else if (quick >= 0)
        app_lightbar_front(a, true, lit, (u16)atoi(temperatures[quick].value));
}

// ---- back

static void back_card(App *a, const LightbarView *bar) {
    static const Color swatches[] = {0xffeb6f92, 0xfff6c177, 0xff9ccfd8, 0xff31748f,
                                     0xffc4a7e7, 0xffebbcba, 0xffffffff};
    static const Option effects[] = {
        {"1", "Static"}, {"2", "Breathing"}, {"3", "Strobe"}, {"4", "Cycle"}, {"5", "Rainbow"}};
    LightbarZones next = bar->state.zones;
    ui_card("Back Aura RGB Lighting");
    bool changed = ui_flip_row("lb-rgb-power", "Back Aura RGB power", NO_HINT, &next.rgb_on, false);
    int effect = ui_segmented_row("lb-effect", "Effect", NO_HINT, effects, COUNT(effects),
                                  bar->state.zones.rgb_on ? ui_fmt("%d", next.effect) : NULL,
                                  false);
    int color = -1;
    ui_row("Swatches", NO_HINT);
    ui_hbox(SPACE_2);
    for (int i = 0; i < (int)COUNT(swatches); i++) {
        Color now = 0xff000000 | (u32)next.r << 16 | (u32)next.g << 8 | next.b;
        if (ui_swatch(ui_fmt("swatch-%d", i), swatches[i],
                      bar->state.zones.rgb_on && now == swatches[i]))
            color = i;
    }
    ui_end();
    ui_end();
    int red = ui_slider_row("lb-r", "Red", NO_HINT, next.r, 255, NULL, false);
    int green = ui_slider_row("lb-g", "Green", NO_HINT, next.g, 255, NULL, false);
    int blue = ui_slider_row("lb-b", "Blue", NO_HINT, next.b, 255, NULL, false);
    ui_end();

    if (effect >= 0) next.effect = (Effect)atoi(effects[effect].value);
    if (color >= 0) {
        next.r = (u8)(swatches[color] >> 16);
        next.g = (u8)(swatches[color] >> 8);
        next.b = (u8)swatches[color];
    }
    if (red >= 0) next.r = (u8)red;
    if (green >= 0) next.g = (u8)green;
    if (blue >= 0) next.b = (u8)blue;
    if (effect >= 0 || color >= 0 || red >= 0 || green >= 0 || blue >= 0)
        next.rgb_on = changed = true; // choosing a colour turns it on
    if (changed) app_lightbar_rgb(a, next.rgb_on, next.effect, next.r, next.g, next.b);
}

// ---- presets

static void presets_card(App *a, const LightbarView *bar) {
    enum { NOTHING, APPLY, SAVE, RESET } what = NOTHING;
    const char *name = NULL;
    ui_card("Presets");
    for (size_t i = 0; i < bar->presets.count; i++) {
        const LightbarPreset *p = &bar->presets.at[i];
        const LightbarZones *z = &p->zones;
        bool active = str_eq(bar->active_preset, p->name);
        ui_push_index((int)i);
        ui_row(p->name, hint(ui_fmt("%sFront: %s (%u%% / %uK) · RGB: %s", active ? "Active · " : "",
                                    z->front_on ? "On" : "Off", z->brightness, z->kelvin,
                                    z->rgb_on ? "On" : "Off")));
        ui_hbox(6);
        int before = what;
        if (ui_button("lb-p-apply", active ? "Applied" : "Apply", BUTTON_PRIMARY, false))
            what = APPLY;
        if (ui_button("lb-p-save", "Save Current", BUTTON_NORMAL, false)) what = SAVE;
        if (ui_button("lb-p-reset", "Reset", BUTTON_NORMAL, false)) what = RESET;
        if ((int)what != before) name = ui_fmt("%s", p->name);
        ui_end();
        ui_end();
        ui_pop_index();
    }
    ui_end();
    if (what == APPLY) app_lightbar_preset_apply(a, name);
    if (what == SAVE) app_lightbar_preset_save(a, name);
    if (what == RESET) app_lightbar_preset_reset(a, name);
}

// ---- automation

static const char *chosen_preset(const LightbarView *bar, const char *otherwise) {
    return form.preset[0] ? form.preset : bar->presets.count ? bar->presets.at[0].name : otherwise;
}

static int rule_rows(const LightbarConfig *c) {
    int remove = -1;
    for (size_t i = 0; i < c->rule_count; i++) {
        ui_push_index((int)i);
        if (ui_button_row("lb-app-del", c->rules[i].process,
                          hint(ui_fmt("Preset: %s", c->rules[i].preset)), "Remove", BUTTON_DANGER,
                          false))
            remove = (int)i;
        ui_pop_index();
    }
    return remove;
}

static bool new_rule_row(const LightbarView *bar) {
    size_t count = bar->presets.count;
    Option *options = NEW_ARRAY(ui_arena(), Option, count + 1);
    for (size_t i = 0; i < count; i++)
        options[i] = (Option){bar->presets.at[i].name, bar->presets.at[i].name};
    ui_card_item();
    ui_hbox_fill(SPACE_2);
    ui_text_field("lb-rule-proc", &form.process, "App name for Light Bar preset", false);
    int pick = ui_dropdown("lb-app-preset", options, count, chosen_preset(bar, NULL), false,
                           DROPDOWN_WIDTH, "Select preset…");
    if (pick >= 0) copy_text(form.preset, sizeof form.preset, options[pick].value);
    bool add = ui_button("lb-rule-add", "Add App Rule", BUTTON_PRIMARY, false);
    ui_end();
    ui_end();
    if (add) ui_focus("lb-rule-proc"); // ready for the next one
    return add;
}

static int slot_rows(const LightbarConfig *c) {
    int remove = -1;
    for (size_t i = 0; i < c->slot_count; i++) {
        const LightbarSlot *s = &c->slots[i];
        ui_push_index((int)i);
        const char *hours = ui_fmt("%02u:%02u – %02u:%02u", s->start_hour, s->start_minute,
                                   s->end_hour, s->end_minute);
        if (ui_button_row("lb-slot-del", hours, hint(ui_fmt("Preset: %s", s->preset)), "Remove",
                          BUTTON_DANGER, false))
            remove = (int)i;
        ui_pop_index();
    }
    return remove;
}

static void automation_card(App *a, const LightbarView *bar) {
    static const Option modes[] = {{"none", "Manual"},
                                   {"app-sync", "AppSync"},
                                   {"schedule", "Schedule"}}; // in the order of LightbarAuto
    static const Option offs[] = {{"none", "Never"}, {"follow-screen-off", "Monitor Standby"}};
    const LightbarConfig *c = &bar->automation;
    ui_card("Light Bar Automation");
    int mode = ui_segmented_row(
        "lb-auto-mode", "Lighting automation",
        hint("Automatically switch Light Bar preset by active app or time of day."), modes,
        COUNT(modes), modes[c->mode].value, false);
    int off = ui_segmented_row("lb-auto-off", "Auto light-off",
                               hint("Turns off the light bar when the monitor enters standby."),
                               offs, COUNT(offs), offs[c->auto_off == BAR_OFF_WITH_SCREEN].value,
                               false);
    if (c->mode == BAR_AUTO_APPS) {
        int remove = rule_rows(c);
        bool add = new_rule_row(bar);
        if (add && app_lightbar_rule_add(a, form.process.text, chosen_preset(bar, "Gaming")))
            text_field_set(&form.process, "");
        else if (remove >= 0)
            app_lightbar_rule_remove(a, (size_t)remove);
    } else if (c->mode == BAR_AUTO_SCHEDULE) {
        int remove = slot_rows(c);
        const char *preset = chosen_preset(bar, "Night");
        bool add = ui_button_row("lb-add-night", "Quick Night Schedule",
                                 hint("Adds a 22:00 – 06:00 slot using the selected preset."),
                                 ui_fmt("Add 22:00–06:00 (%s)", preset), BUTTON_PRIMARY, false);
        if (add)
            app_lightbar_night_slot_add(a, preset);
        else if (remove >= 0)
            app_lightbar_slot_remove(a, (size_t)remove);
    }
    ui_end();
    if (mode >= 0) app_lightbar_auto_mode(a, (LightbarAuto)mode);
    if (off >= 0) app_lightbar_auto_off(a, off ? BAR_OFF_WITH_SCREEN : BAR_OFF_NONE);
}

void lightbar_page(App *a) {
    if (!a->lightbar_loaded || !a->has_lightbar) return;
    const LightbarView *bar = &a->lightbar;
    if (bar->state.overpower) {
        ui_card("Power Warning");
        ui_row("USB Over-Power Detected",
               hint_warning("Lower front brightness or switch USB port to prevent throttling."));
        ui_badge("Throttled", palette->love);
        ui_end();
        ui_end();
    }
    front_card(a, bar);
    back_card(a, bar);
    presets_card(a, bar);
    automation_card(a, bar);
}
