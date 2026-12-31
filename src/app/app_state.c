// Reading the state: settings against their baseline, the footer, which pages exist, and names to
// show.
#include "app_parts.h"
#include "base/clock.h"
#include "base/str_list.h"
#include "base/text.h"
#include "desktop/overlay.h"
#include <stdio.h>
#include <string.h>

enum { BADGE_DELAY_MS = 120, LINGER_MS = 2500 };

bool same_display_id(const char *a, const char *b) {
    size_t a_len = strcspn(a, "#"),
           b_len = strcspn(b, "#"); // "#1" tells apart two monitors of a cloned desktop
    if (a_len != b_len) return false;
    for (size_t i = 0; i < a_len; i++)
        if (to_lower((u8)a[i]) != to_lower((u8)b[i])) return false;
    return true;
}

// ---- one setting

size_t feature_choices(const FeatureState *f, const Choice *out[MAX_CHOICES]) {
    size_t count = 0;
    for (size_t i = 0; i < f->def.choice_count && i < MAX_CHOICES; i++) {
        if (f->offered[i / 64] >> i % 64 & 1) out[count++] = &f->def.choices[i];
    }
    return count;
}

const Choice *feature_choice_named(const FeatureState *f, const char *name) {
    const Choice *choices[MAX_CHOICES];
    size_t count = feature_choices(f, choices);
    for (size_t i = 0; i < count; i++)
        if (str_eq(choices[i]->name, name)) return choices[i];
    return NULL;
}

static void plain_text(char out[32], u16 current, u16 max) {
    snprintf(out, 32, "%u / %u", current, max);
}

bool feature_has_scaled_text(const FeatureState *f) {
    char plain[32];
    plain_text(plain, f->current, f->max);
    return f->def.kind == KIND_CONTINUOUS && *f->text && !str_eq(f->text, plain);
}

void feature_set_current(FeatureState *f, u16 value) {
    char plain[32];
    bool keeps_text =
        !*f->text || feature_has_scaled_text(f); // nits, Kelvin: only the worker knows the new text
    f->current = value;
    plain_text(plain, value, f->max);
    if (!keeps_text) copy_text(f->text, sizeof f->text, plain);
}

bool feature_pending(const FeatureState *f) {
    return f->pending_seq && now_ms() - f->pending_since >= BADGE_DELAY_MS;
}

// ---- finding things

AppMonitor *app_monitor(App *a) {
    return a->active < a->monitor_count ? &a->monitors[a->active] : NULL;
}

FeatureState *monitor_feature_state(AppMonitor *m, const char *key) {
    for (size_t i = 0; m && i < m->feature_count; i++)
        if (str_eq(m->features[i].def.key, key)) return &m->features[i];
    return NULL;
}

const FeatureState *app_feature(const App *a, const char *key) {
    if (a->active >= a->monitor_count) return NULL;
    const FeatureState *f = monitor_feature_state(&a->monitors[a->active], key);
    return f && f->supported ? f : NULL;
}

const OsDisplay *app_os_display(const App *a) {
    if (a->active >= a->monitor_count) return NULL;
    for (size_t i = 0; i < a->os_display_count; i++) {
        if (same_display_id(a->os_displays[i].id, a->monitors[a->active].id))
            return &a->os_displays[i];
    }
    return NULL;
}

// ---- the baseline

const Baseline *monitor_baseline(const AppMonitor *m, const char *key) {
    for (size_t i = 0; i < m->baseline_count; i++)
        if (str_eq(m->baselines[i].key, key)) return &m->baselines[i];
    return NULL;
}

void baseline_take(AppMonitor *m, const FeatureState *f) {
    if (!f->supported || !f->undoable) return;
    if (!m->baselines) m->baselines = NEW_ARRAY(&m->baselines_arena, Baseline, MAX_FEATURES);
    Baseline *b = (Baseline *)monitor_baseline(m, f->def.key);
    if (!b && m->baseline_count == MAX_FEATURES) return;
    if (!b) b = &m->baselines[m->baseline_count++];
    *b = (Baseline){.key = f->def.key,
                    .kind = (Kind)f->def.kind,
                    .number = f->current,
                    .on = f->on,
                    .choice = f->selected};
}

static bool differs(const Baseline *b, const FeatureState *f) {
    if (!f->supported || feature_locked(f) || b->kind != (Kind)f->def.kind) return false;
    switch (b->kind) {
    case KIND_CONTINUOUS: return f->current != b->number;
    case KIND_TOGGLE: return f->on != b->on;
    case KIND_ENUM: return !str_eq(f->selected, b->choice);
    default: return false;
    }
}

bool app_feature_changed(const App *a, size_t monitor, const FeatureState *f) {
    if (monitor >= a->monitor_count || a->monitors[monitor].comparing) return false;
    if (a->idle_dimmed && str_eq(f->def.key, "brightness")) return false; // not the person's doing
    const Baseline *b = monitor_baseline(&a->monitors[monitor], f->def.key);
    return b && differs(b, f);
}

bool app_feature_undoable(const App *a, size_t monitor, const char *key) {
    return monitor < a->monitor_count && monitor_baseline(&a->monitors[monitor], key);
}

size_t app_changed_count(const App *a, size_t monitor) {
    if (monitor >= a->monitor_count) return 0;
    const AppMonitor *m = &a->monitors[monitor];
    size_t count = 0;
    for (size_t i = 0; i < m->feature_count; i++)
        count += app_feature_changed(a, monitor, &m->features[i]);
    return count;
}

char *app_changes_summary(const App *a, Arena *t) {
    StrList parts = {.arena = t};
    for (size_t i = 0; i < a->monitor_count; i++) {
        size_t n = app_changed_count(a, i);
        if (n)
            list_push(&parts, str_fmt(t, "%s (%zu %s)", a->monitors[i].model, n,
                                      n == 1 ? "change" : "changes"));
    }
    return list_join(t, &parts, ", ");
}

// ---- the footer

static bool footer_needed(const App *a, size_t i) {
    return a->monitors[i].comparing || app_changed_count(a, i) > 0;
}

bool app_footer_visible(const App *a, size_t monitor) {
    if (monitor >= a->monitor_count || !a->monitors[monitor].loaded) return false;
    return footer_needed(a, monitor) || a->monitors[monitor].footer_linger;
}

void app_forget_footer(AppMonitor *m) {
    m->footer_no_linger = true;
    m->footer_linger = false;
}

// The footer stays for a moment after the last change is gone. Dragging a slider past its old value
// would make it flicker.
void app_sync_footer(App *a) {
    for (size_t i = 0; i < a->monitor_count; i++) {
        AppMonitor *m = &a->monitors[i];
        bool was_active = m->footer_active;
        m->footer_active = footer_needed(a, i);
        if (m->footer_active) {
            m->footer_linger = false;
        } else if (m->footer_no_linger) {
            m->footer_no_linger = m->footer_linger = false;
        } else if (was_active) {
            m->footer_linger = true;
            a->linger_until = now_ms() + LINGER_MS;
        }
    }
}

// ---- waiting for an answer

void app_wake_for_badge(App *a, u64 since) {
    u64 at = since + BADGE_DELAY_MS;
    if (!a->badge_at || at < a->badge_at) a->badge_at = at;
}

void app_mark_pending(App *a, AppMonitor *m, const char *key, u32 seq) {
    FeatureState *f = monitor_feature_state(m, key);
    if (!f || !seq) return;
    f->pending_seq = seq;
    f->pending_since = now_ms();
    app_wake_for_badge(a, f->pending_since);
    if (str_eq(key, "mode")) m->reloading_mode = true;
}

// ---- pages, theme, target mode

static bool has_page_features(const AppMonitor *m, Page p) {
    for (size_t i = 0; m && i < m->feature_count; i++) {
        if (feature_page(&m->features[i].def) == p && !feature_hidden(&m->features[i].def))
            return true;
    }
    return false;
}

static bool page_exists(App *a, Page p) {
    const AppMonitor *m = app_monitor(a);
    switch (p) {
    case PAGE_PICTURE:
    case PAGE_HOTKEYS:
    case PAGE_PROFILES:
    case PAGE_SETTINGS: return true;
    case PAGE_LIGHTBAR: return a->has_lightbar;
    case PAGE_SPATIAL: return m && m->is_dock;
    case PAGE_ZENSCREEN: return m && m->line == LINE_PORTABLE;
    case PAGE_PROART:
        return a->has_dial || (m && (m->line == LINE_PROART || m->is_self_calibrating));
    default: return has_page_features(m, p);
    }
}

// Whether enough is known to say that a page does not exist. Until then a page that was asked for
// stays open.
static bool can_judge_page(App *a, Page p) {
    const AppMonitor *m = app_monitor(a);
    switch (p) {
    case PAGE_PICTURE:
    case PAGE_HOTKEYS:
    case PAGE_PROFILES:
    case PAGE_SETTINGS: return true;
    case PAGE_LIGHTBAR: return a->lightbar_loaded;
    case PAGE_PROART: return m && m->loaded && a->dial_loaded;
    default: return m && m->loaded;
    }
}

void app_sync_pages(App *a) {
    a->visible_pages = 0;
    for (int p = 0; p < PAGE_COUNT; p++)
        if (page_exists(a, (Page)p)) a->visible_pages |= 1u << p;
    if (!page_visible(a, a->page) && can_judge_page(a, a->page)) a->page = PAGE_PICTURE;
}

void app_show_page(App *a, Page p) {
    a->page = p;
    a->dirty = true;
    app_sync_pages(a);
}

static PaletteName palette_for(ProductLine line) {
    switch (line) {
    case LINE_GAMING: return PALETTE_ROG;
    case LINE_PROART: return PALETTE_PROART;
    default: return PALETTE_STANDARD;
    }
}

void app_sync_theme(App *a) {
    static const PaletteName fixed[THEME_COUNT] = {
        [THEME_ROSE_PINE] = PALETTE_ROSE_PINE,
        [THEME_ROSE_PINE_LIGHT] = PALETTE_ROSE_PINE_LIGHT,
        [THEME_ROG] = PALETTE_ROG,
        [THEME_STANDARD] = PALETTE_STANDARD,
        [THEME_PROART] = PALETTE_PROART,
    };
    const AppMonitor *m = app_monitor(a);
    Theme theme = a->settings.theme;
    a->palette = theme == THEME_AUTO ? palette_for(m ? m->line : LINE_UNKNOWN) : fixed[theme];
}

void app_sync_target_mode(App *a) {
    const AppMonitor *m = app_monitor(a);
    const OsDisplay *d = a->settings.target_mode && m && m->is_oled ? app_os_display(a) : NULL;
    const ScreenRect *s = d ? &d->work_area : NULL;
    overlay_target_mode(s ? &(Rect){s->x, s->y, s->w, s->h} : NULL);
}

// ---- names

char *app_monitor_label(const App *a, size_t monitor, Arena *t) {
    const char *model = a->monitors[monitor].model;
    size_t alike = 0;
    for (size_t i = 0; i < a->monitor_count; i++)
        alike += str_eq(a->monitors[i].model, model);
    return alike > 1 ? str_fmt(t, "%s (%zu)", model, monitor + 1) : str_dup(t, model);
}

char *app_monitor_meta(const App *a, size_t monitor, Arena *t) {
    const AppMonitor *m = &a->monitors[monitor];
    const char *tag = m->is_oled ? "OLED" : m->line == LINE_PROART ? "ProArt" : "";
    return str_fmt(t, "%s%s%s", tag, *tag && *m->connector ? " · " : "", m->connector);
}

bool app_update_banner(const App *a) {
    return a->has_update && a->update.available && !str_eq(a->update.tag, a->update_dismissed);
}
