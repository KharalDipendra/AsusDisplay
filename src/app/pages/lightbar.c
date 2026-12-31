// The ROG light bar: white light to the front, coloured light on the wall behind the monitor,
// presets and when to switch them.
#include "pages.h"
#include "base/text.h"

enum { WARMEST = 2700, KELVIN_RANGE = 3800 };
enum { BRIGHTNESS_AFTER_0 = 70 }; // what to come back with

static struct {
    TextField process;
    char preset[128];
} form;

// ---- front

static void front_card(Ui *ui, App *a, const LightbarView *bar) {
    static const Option temperatures[] = {
        {2700, "2700K"}, {3650, "3650K"}, {4600, "4600K"}, {5550, "5550K"}, {6500, "6500K"}};
    const LightbarZones *z = &bar->state.zones;
    u8 lit = z->brightness ? z->brightness : BRIGHTNESS_AFTER_0;
    const char *firmware = bar->state.firmware ? ui_fmt(ui, " · FW %s", bar->state.firmware) : "";
    bool on = z->front_on;
    int level = z->brightness, quick = z->kelvin;
    int warmth = MAX(z->kelvin, WARMEST) - WARMEST; // above the warmest
    ui_card(ui, "Front White Light");
    bool switched = ui_switch_row(ui, "lb-front-power", "Front light power",
                                  hint(ui_fmt(ui, "%zu device(s)%s", bar->count, firmware)), &on,
                                  false);
    bool dimmed = ui_slider_row(ui, "lb-level", "Front brightness", NO_HINT, &level, 100,
                                ui_fmt(ui, "%u%%", z->brightness), false);
    bool warmed = ui_slider_row(ui, "lb-kelvin", "Color temperature", NO_HINT, &warmth,
                                KELVIN_RANGE, ui_fmt(ui, "%u K", z->kelvin), false);
    bool picked = ui_segmented_row(ui, "lb-temp-quick", "Quick temperature", NO_HINT,
                                   OPTIONS(temperatures), &quick, false);
    ui_end(ui);
    if (switched)
        app_lightbar_front(a, on, on ? lit : z->brightness, z->kelvin);
    else if (dimmed)
        app_lightbar_front(a, level > 0, (u8)level, z->kelvin);
    else if (warmed)
        app_lightbar_front(a, true, lit, (u16)(WARMEST + warmth));
    else if (picked)
        app_lightbar_front(a, true, lit, (u16)quick);
}

// ---- back

static void back_card(Ui *ui, App *a, const LightbarView *bar) {
    static const Color swatches[] = {0xffeb6f92, 0xfff6c177, 0xff9ccfd8, 0xff31748f,
                                     0xffc4a7e7, 0xffebbcba, 0xffffffff};
    static const Option effects[] = {
        {1, "Static"}, {2, "Breathing"}, {3, "Strobe"}, {4, "Cycle"}, {5, "Rainbow"}};
    LightbarZones next = bar->state.zones;
    const bool lit = next.rgb_on;
    const Color now = 0xff000000 | (u32)next.r << 16 | (u32)next.g << 8 | next.b;
    int effect = lit ? (int)next.effect : -1, red = next.r, green = next.g, blue = next.b;
    ui_card(ui, "Back Aura RGB Lighting");
    bool switched = ui_switch_row(ui, "lb-rgb-power", "Back Aura RGB power", NO_HINT, &next.rgb_on,
                                  false);
    bool changed = ui_segmented_row(ui, "lb-effect", "Effect", NO_HINT, OPTIONS(effects), &effect,
                                    false);

    ui_row(ui, "Swatches", NO_HINT);
    ui_hbox(ui, SPACE_2);
    for (int i = 0; i < (int)COUNT(swatches); i++) {
        const Color color = swatches[i];
        if (!ui_swatch(ui, ui_fmt(ui, "swatch-%d", i), color, lit && now == color)) continue;
        red = (u8)(color >> 16);
        green = (u8)(color >> 8);
        blue = (u8)color;
        changed = true;
    }
    ui_end(ui);
    ui_end(ui);
    changed |= ui_slider_row(ui, "lb-r", "Red", NO_HINT, &red, 255, NULL, false);
    changed |= ui_slider_row(ui, "lb-g", "Green", NO_HINT, &green, 255, NULL, false);
    changed |= ui_slider_row(ui, "lb-b", "Blue", NO_HINT, &blue, 255, NULL, false);
    ui_end(ui);

    if (effect >= 0) next.effect = (Effect)effect;
    if (changed) next.rgb_on = true; // choosing a colour turns it on
    if (changed || switched)
        app_lightbar_rgb(a, next.rgb_on, next.effect, (u8)red, (u8)green, (u8)blue);
}

// ---- presets

static void presets_card(Ui *ui, App *a, const LightbarView *bar) {
    enum { NOTHING, APPLY, SAVE, RESET } what = NOTHING;
    const char *name = NULL;
    ui_card(ui, "Presets");
    for (size_t i = 0; i < bar->presets.count; i++) {
        const LightbarPreset *p = &bar->presets.at[i];
        const LightbarZones *z = &p->zones;
        bool active = str_eq(bar->active_preset, p->name);
        ui_push_index(ui, (int)i);
        ui_row(ui, p->name,
               hint(ui_fmt(ui, "%sFront: %s (%u%% / %uK) · RGB: %s", active ? "Active · " : "",
                           z->front_on ? "On" : "Off", z->brightness, z->kelvin,
                           z->rgb_on ? "On" : "Off")));
        ui_hbox(ui, 6);
        int before = what;
        if (ui_button(ui, "lb-p-apply", active ? "Applied" : "Apply", BUTTON_PRIMARY, false))
            what = APPLY;
        if (ui_button(ui, "lb-p-save", "Save Current", BUTTON_NORMAL, false)) what = SAVE;
        if (ui_button(ui, "lb-p-reset", "Reset", BUTTON_NORMAL, false)) what = RESET;
        if ((int)what != before) name = ui_fmt(ui, "%s", p->name);
        ui_end(ui);
        ui_end(ui);
        ui_pop_index(ui);
    }
    ui_end(ui);
    if (what == APPLY) app_lightbar_preset_apply(a, name);
    if (what == SAVE) app_lightbar_preset_save(a, name);
    if (what == RESET) app_lightbar_preset_reset(a, name);
}

// ---- automation

static const char *chosen_preset(const LightbarView *bar, const char *otherwise) {
    if (form.preset[0]) return form.preset;
    return bar->presets.count ? bar->presets.at[0].name : otherwise;
}

static int rule_rows(Ui *ui, const LightbarConfig *c) {
    int remove = -1;
    for (size_t i = 0; i < c->rule_count; i++) {
        ui_push_index(ui, (int)i);
        if (ui_button_row(ui, "lb-app-del", c->rules[i].process,
                          hint(ui_fmt(ui, "Preset: %s", c->rules[i].preset)), "Remove",
                          BUTTON_DANGER, false))
            remove = (int)i;
        ui_pop_index(ui);
    }
    return remove;
}

static bool new_rule_row(Ui *ui, const LightbarView *bar) {
    size_t count = bar->presets.count;
    Option *options = NEW_ARRAY(ui_arena(ui), Option, count + 1);
    int preset = -1;
    for (size_t i = 0; i < count; i++) {
        const char *name = bar->presets.at[i].name;
        options[i] = (Option){(int)i, name};
        if (preset < 0 && str_eq(name, chosen_preset(bar, NULL))) preset = (int)i;
    }
    ui_card_item(ui);
    ui_hbox_fill(ui, SPACE_2);
    ui_text_field(ui, "lb-rule-proc", &form.process, "App name for Light Bar preset", false);
    if (ui_dropdown(ui, "lb-app-preset", (Options){options, count}, &preset, "Select preset…",
                    false))
        copy_text(form.preset, sizeof form.preset, options[preset].label);
    bool add = ui_button(ui, "lb-rule-add", "Add App Rule", BUTTON_PRIMARY, false);
    ui_end(ui);
    ui_end(ui);
    if (add) ui_focus(ui, "lb-rule-proc"); // ready for the next one
    return add;
}

static int slot_rows(Ui *ui, const LightbarConfig *c) {
    int remove = -1;
    for (size_t i = 0; i < c->slot_count; i++) {
        const LightbarSlot *s = &c->slots[i];
        ui_push_index(ui, (int)i);
        const char *hours = ui_fmt(ui, "%02u:%02u – %02u:%02u", s->start_hour, s->start_minute,
                                   s->end_hour, s->end_minute);
        if (ui_button_row(ui, "lb-slot-del", hours, hint(ui_fmt(ui, "Preset: %s", s->preset)),
                          "Remove", BUTTON_DANGER, false))
            remove = (int)i;
        ui_pop_index(ui);
    }
    return remove;
}

static void automation_card(Ui *ui, App *a, const LightbarView *bar) {
    static const Option modes[] = {
        {BAR_AUTO_NONE, "Manual"}, {BAR_AUTO_APPS, "AppSync"}, {BAR_AUTO_SCHEDULE, "Schedule"}};
    static const Option offs[] = {{BAR_OFF_NONE, "Never"},
                                  {BAR_OFF_WITH_SCREEN, "Monitor Standby"}};
    const LightbarConfig *c = &bar->automation;
    int mode = (int)c->mode;
    int off = c->auto_off == BAR_OFF_WITH_SCREEN ? BAR_OFF_WITH_SCREEN : BAR_OFF_NONE;
    ui_card(ui, "Light Bar Automation");
    bool mode_picked = ui_segmented_row(
        ui, "lb-auto-mode", "Lighting automation",
        hint("Automatically switch Light Bar preset by active app or time of day."), OPTIONS(modes),
        &mode, false);
    bool off_picked = ui_segmented_row(
        ui, "lb-auto-off", "Auto light-off",
        hint("Turns off the light bar when the monitor enters standby."), OPTIONS(offs), &off,
        false);
    if (c->mode == BAR_AUTO_APPS) {
        int remove = rule_rows(ui, c);
        bool add = new_rule_row(ui, bar);
        if (add && app_lightbar_rule_add(a, form.process.text, chosen_preset(bar, "Gaming")))
            text_field_set(&form.process, "");
        else if (remove >= 0)
            app_lightbar_rule_remove(a, (size_t)remove);
    } else if (c->mode == BAR_AUTO_SCHEDULE) {
        int remove = slot_rows(ui, c);
        const char *preset = chosen_preset(bar, "Night");
        bool add = ui_button_row(ui, "lb-add-night", "Quick Night Schedule",
                                 hint("Adds a 22:00 – 06:00 slot using the selected preset."),
                                 ui_fmt(ui, "Add 22:00–06:00 (%s)", preset), BUTTON_PRIMARY, false);
        if (add)
            app_lightbar_night_slot_add(a, preset);
        else if (remove >= 0)
            app_lightbar_slot_remove(a, (size_t)remove);
    }
    ui_end(ui);
    if (mode_picked) app_lightbar_auto_mode(a, (LightbarAuto)mode);
    if (off_picked) app_lightbar_auto_off(a, (LightbarAutoOff)off);
}

void lightbar_page(Ui *ui, App *a) {
    if (!a->lightbar_loaded || !a->has_lightbar) return;
    const LightbarView *bar = &a->lightbar;
    if (bar->state.overpower) {
        ui_card(ui, "Power Warning");
        ui_row(ui, "USB Over-Power Detected",
               hint_warning("Lower front brightness or switch USB port to prevent throttling."));
        ui_badge(ui, "Throttled", ui_colors(ui)->love);
        ui_end(ui);
        ui_end(ui);
    }
    front_card(ui, a, bar);
    back_card(ui, a, bar);
    presets_card(ui, a, bar);
    automation_card(ui, a, bar);
}
