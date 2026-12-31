// What each global shortcut does to a monitor.
#include "worker.h"
#include "base/text.h"
#include <stdio.h>

// Shortcuts that only move a value up or down.
typedef struct {
    const char *key;
    int amount;
} Step;
static const Step STEPS[HK_COUNT] = {
    [HK_BRIGHTNESS_UP] = {"brightness", 5}, [HK_BRIGHTNESS_DOWN] = {"brightness", -5},
    [HK_CONTRAST_UP] = {"contrast", 5},     [HK_CONTRAST_DOWN] = {"contrast", -5},
    [HK_SATURATION_UP] = {"saturation", 5}, [HK_SATURATION_DOWN] = {"saturation", -5},
    [HK_OVERDRIVE_UP] = {"od", 1},          [HK_OVERDRIVE_DOWN] = {"od", -1},
    [HK_BLUE_LIGHT_UP] = {"blue-light", 1}, [HK_BLUE_LIGHT_DOWN] = {"blue-light", -1},
};

static size_t monitor_for_hotkey(Worker *w, bool under_mouse) {
    size_t picked = MIN(w->active, w->monitor_count - 1);
    if (!under_mouse) return picked;
    Arena t = {0};
    const char *id = os_monitor_under_cursor(&t);
    for (size_t i = 0; id && i < w->monitor_count; i++) {
        if (!same_display_id(w->monitors[i].m->id, id)) continue;
        picked = i;
        break;
    }
    arena_release(&t);
    return picked;
}

static void write_name(Worker *w, size_t index, const char *key, const char *input) {
    worker_write_and_keep(w, index, key, input, false);
}
static void write_number(Worker *w, size_t index, const char *key, int value) {
    char text[16];
    snprintf(text, sizeof text, "%d", value);
    write_name(w, index, key, text);
}

// The next or previous choice. `wrap` goes on at the other end of the list.
static void next_choice(Worker *w, size_t index, const char *key, int step, bool wrap) {
    FeatureState s;
    if (!worker_read_state(w, index, key, &s)) return;
    const Choice *choices[MAX_CHOICES];
    int count = (int)feature_choices(&s, choices), at = 0;
    if (!count) return;
    for (int i = 0; i < count; i++)
        if (str_eq(choices[i]->name, s.selected)) at = i;
    int next = wrap ? (at + step + count) % count : CLAMP(at + step, 0, count - 1);
    write_name(w, index, key, choices[next]->name);
}

static void toggle_osd(Worker *w, size_t index) {
    int open_on = w->osd_open_on;
    w->osd_open_on = -1;
    if (open_on >= 0) worker_osd_key(w, (size_t)open_on, OSD_CLOSE);
    if (open_on != (int)index && worker_osd_key(w, index, OSD_OPEN)) w->osd_open_on = (int)index;
}

static void toggle_crosshair(Worker *w, size_t index) {
    FeatureState s;
    if (!worker_read_state(w, index, "crosshair", &s)) return;
    const char *next = s.current ? "off" : "1";
    const Choice *choices[MAX_CHOICES];
    size_t count = s.current ? 0 : feature_choices(&s, choices);
    for (size_t i = 0; i < count; i++) {
        if (!choices[i]->raw) continue;
        next = choices[i]->name;
        break;
    }
    write_name(w, index, "crosshair", next);
}

// Off, or back to the layout that was used last.
static void toggle_pip(Worker *w, size_t index) {
    FeatureState s;
    if (!worker_read_state(w, index, "pip-mode", &s)) return;
    if (s.current) w->last_pip_mode = s.current;
    write_number(w, index, "pip-mode", s.current ? 0 : MAX(w->last_pip_mode, 1));
}

static void switch_kvm(Worker *w, size_t index, HotkeyAction action) {
    Vcp kvm;
    if (!monitor_get(worker_monitor(w, index), VCP_KVM, &kvm, NULL)) return;
    int next = action == HK_TOGGLE_KVM ? (kvm.current == 1 ? 2 : 1) : (kvm.current == 2 ? 3 : 2);
    write_number(w, index, "kvm", next);
}

void worker_hotkey(Worker *w, HotkeyAction action, bool under_mouse) {
    if (!w->monitor_count || action >= HK_COUNT) return;
    size_t index = monitor_for_hotkey(w, under_mouse);
    if (STEPS[action].key) {
        char step[16];
        snprintf(step, sizeof step, "%+d", STEPS[action].amount);
        write_name(w, index, STEPS[action].key, step);
        return;
    }
    FeatureState s;
    switch (action) {
    case HK_EZ_OSD_TOGGLE: toggle_osd(w, index); break;
    case HK_TOGGLE_CROSSHAIR: toggle_crosshair(w, index); break;
    case HK_TOGGLE_PIP_PBP: toggle_pip(w, index); break;
    case HK_TOGGLE_KVM:
    case HK_SWITCH_KVM_USB: switch_kvm(w, index, action); break;
    case HK_SHADOW_BOOST_UP: next_choice(w, index, "shadow-boost", 1, false); break;
    case HK_SHADOW_BOOST_DOWN: next_choice(w, index, "shadow-boost", -1, false); break;
    case HK_CYCLE_FPS_COUNTER: next_choice(w, index, "fps-counter", 1, true); break;
    case HK_CYCLE_INPUT: next_choice(w, index, "input", 1, true); break;
    case HK_TOGGLE_ASCR:
        if (!worker_read_state(w, index, "ascr", &s)) break;
        write_name(w, index, "ascr",
                   s.on || (s.def.kind != KIND_TOGGLE && s.current) ? "off" : "on");
        break;
    case HK_TOGGLE_POWER_SAVING:
        if (worker_read_state(w, index, "power-saving", &s))
            write_number(w, index, "power-saving", s.current ? 0 : 1);
        break;
    default: break;
    }
}
