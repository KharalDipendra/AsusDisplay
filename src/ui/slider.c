// The slider: a rail with a thumb for the mouse, the wheel and the arrow keys, and the value as
// text next to it.
#include "controls.h"
#include "shell.h"
#include "ui_state.h"
#include "base/types.h"

#define FAST_STEP 5 // with Shift

// The value below the mouse. The thumb's middle goes from half a thumb after the left end to half a
// thumb before the right one.
static int value_under_mouse(const Ui *ui, const Hit *slider, int max) {
    float thumb = SLIDER_THUMB * ui->scale;
    float x = (float)(ui->input.mouse_x - slider->at.x) - thumb / 2;
    float ratio = x / MAX((float)slider->at.w - thumb, 1);
    return (int)(CLAMP(ratio, 0, 1) * (float)max + 0.5f);
}

static int value_after_key(Ui *ui, int value, int max) {
    static const struct {
        int key, step;
    } keys[] = {
        {KEY_LEFT, -1}, {KEY_DOWN, -1},       {KEY_RIGHT, 1},
        {KEY_UP, 1},    {KEY_PAGE_DOWN, -10}, {KEY_PAGE_UP, 10},
    };
    for (size_t i = 0; i < COUNT(keys); i++) {
        if (ui_key(ui, 0, keys[i].key)) return value + keys[i].step;
        if (ui_key(ui, MOD_SHIFT, keys[i].key)) return value + FAST_STEP * keys[i].step;
    }
    if (ui_key(ui, 0, KEY_HOME)) return 0;
    if (ui_key(ui, 0, KEY_END)) return max;
    return value;
}

static int value_after_input(Ui *ui, u32 id, int value, int max) {
    const FrameInput *now = &ui->input.now;
    Touch touch = ui_touch(ui, id);
    if (touch.held && now->pointing) {
        const Hit *slider = hits_find(&ui->hits, id);
        return slider ? value_under_mouse(ui, slider, max) : value;
    }
    if (now->wheeled == id)
        return value + now->wheel_steps * (now->mods & MOD_SHIFT ? FAST_STEP : 1);
    return touch.focused ? value_after_key(ui, value, max) : value;
}

bool ui_slider(Ui *ui, const char *id, int *value, int max, const char *readout, bool disabled) {
    max = MAX(max, 1);
    const int before = CLAMP(*value, 0, max);
    int after = before;
    Box box = clickable_box(ui, id, disabled);
    Touch touch = ui_touch(ui, box.id);
    if (!disabled) after = value_after_input(ui, box.id, before, max);
    after = CLAMP(after, 0, max);

    ui_box(ui, (Box){.width = 300, .gap = SPACE_3, .align = ALIGN_CENTER, .rigid = true});
    box.grow = true;
    box.rigid = false;
    box.min_width = 160;
    box.height = CONTROL_HEIGHT;
    if (touch.hovered) box.opacity = 0.95f;
    Node *node = ui_add(ui, NODE_SLIDER, box);
    node->slider.ratio = disabled ? 0 : (float)after / (float)max;
    node->slider.held = touch.held;

    if (disabled)
        readout = "–";
    else if (!readout)
        readout = ui_fmt(ui, "%d", after);
    ui_box(ui, (Box){.width = 68, .pack = PACK_END, .rigid = true});
    ui_text_line(ui, readout, TYPE_NUM, WEIGHT_REGULAR, ui->palette->subtle);
    ui_end(ui);
    ui_end(ui);

    if (after == before) return false;
    *value = after;
    return ui_acted(ui);
}
