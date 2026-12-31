// The ProArt dial, and what is common to it and the light bar.
#include "gadget_care.h"
#include "monitor/dial_owner.h"

// ---- finding the dial

static void publish_dial(const DialInfo *info) {
    Event e = {.kind = EVENT_DIAL};
    if (info) {
        e.dial = NEW(&e.arena, DialInfo);
        *e.dial = *info;
    }
    event_send(e);
}

static void close_dial(GadgetCare *g) {
    if (g->has_dial) hid_close(&g->dial);
    g->has_dial = false;
}

static bool find_dial(GadgetCare *g) {
    close_dial(g);
    g->has_dial = dial_open(&g->dial);
    return g->has_dial;
}

static void search_dial(GadgetCare *g, bool also_none) {
    DialInfo info;
    if (find_dial(g) && dial_info(&g->dial, &info, NULL)) {
        publish_dial(&info);
        return;
    }
    close_dial(g);
    if (also_none) publish_dial(NULL);
}

// ---- changing it

static bool write_dial(GadgetCare *g, const Request *r, Err *err) {
    if (r->kind == REQUEST_DIAL_MODE) return dial_set_mode(&g->dial, r->dial_mode, err);
    return dial_set_vibration(&g->dial, r->dial_vibration.on, err);
}

// One that was unplugged and came back has to be found again first.
static bool change_dial(GadgetCare *g, const Request *r, const char *failure) {
    Err err;
    if (!g->has_dial && !find_dial(g)) return false;
    if (!write_dial(g, r, NULL)) {
        bool is_there = find_dial(g);
        if (!is_there || !write_dial(g, r, &err)) {
            close_dial(g);
            publish_dial(NULL);
            if (is_there) event_message(true, "%s: %s", failure, err.msg);
            return false;
        }
    }
    DialInfo info;
    publish_dial(dial_info(&g->dial, &info, NULL) ? &info : NULL);
    return true;
}

static void set_dial_mode(GadgetCare *g, const Request *r) {
    if (!change_dial(g, r, "Dial mode change failed") || r->dial_mode != DIAL_OSD) return;
    Monitor *m = desk_monitor(g->desk, g->desk->shown);
    if (m) monitor_claim_dial(m);
}

static const MenuKey KEYS[] = {
    [DIAL_UP] = MENU_UP,
    [DIAL_DOWN] = MENU_DOWN,
    [DIAL_RIGHT] = MENU_RIGHT,
    [DIAL_LEFT] = MENU_LEFT,
    [DIAL_ENTER] = MENU_ENTER,
    [DIAL_CLOSE] = MENU_CLOSE,
    [DIAL_INPUT] = MENU_INPUT,
    [DIAL_SHORTCUT_1] = MENU_SHORTCUT_1,
    [DIAL_SHORTCUT_2] = MENU_SHORTCUT_2,
};

void gadgets_read_dial(GadgetCare *g, ShortcutActions *menu) {
    u8 report[DIAL_REPORT_LEN];
    DialAction actions[DIAL_MAX_ACTIONS];
    int len = 0;
    while (g->has_dial && (len = hid_read(&g->dial, report, sizeof report, 0, NULL)) > 0) {
        size_t count = dial_parse_report(report, (size_t)len, actions);
        for (size_t i = 0; i < count; i++)
            menu_press(menu, g->desk, KEYS[actions[i]]);
    }
    if (len >= 0) return;
    // It was unplugged. The next search finds it when it is back.
    close_dial(g);
    publish_dial(NULL);
    gadgets_search_soon(g);
}

// ---- both

void gadgets_open(GadgetCare *g, Desk *d) {
    *g = (GadgetCare){.desk = d};
    gadgets_search_soon(g);
    lightbar_care_open(&g->lightbar);
}

void gadgets_close(GadgetCare *g) {
    lightbar_care_close(&g->lightbar);
    close_dial(g);
}

bool gadgets_request(GadgetCare *g, const Request *r) {
    if (r->kind == REQUEST_FIND_DIAL || r->kind == REQUEST_FIND_LIGHTBAR) gadgets_search_soon(g);
    switch (r->kind) {
    case REQUEST_FIND_DIAL: search_dial(g, true); return true;
    case REQUEST_DIAL_MODE: set_dial_mode(g, r); return true;
    case REQUEST_DIAL_VIBRATION: change_dial(g, r, "Dial haptic toggle failed"); return true;
    default: return lightbar_care_request(&g->lightbar, r);
    }
}

bool gadgets_need_lightbar_rules(const GadgetCare *g) {
    return lightbar_care_has_rules(&g->lightbar);
}
bool gadgets_need_programs(const GadgetCare *g) {
    return lightbar_care_needs_programs(&g->lightbar);
}
void gadgets_follow_rules(GadgetCare *g, const RunningApps *running) {
    lightbar_care_follow_rules(&g->lightbar, g->desk, running);
}

bool gadgets_need_search(const GadgetCare *g) {
    return !g->lightbar.count || !g->has_dial;
}

// The longest pause is the one after which the service wakes up anyway.
enum { SHORTEST_PAUSE_MS = 15000, LONGEST_PAUSE_MS = 60000 };

void gadgets_search_soon(GadgetCare *g) {
    g->search_pause_ms = SHORTEST_PAUSE_MS;
}
void gadgets_search(GadgetCare *g) {
    bool is_first = !g->was_searched, had_none = !g->lightbar.count && !g->has_dial;
    g->was_searched = true;
    if (!g->lightbar.count) lightbar_care_search(&g->lightbar, is_first);
    if (!g->has_dial) search_dial(g, is_first);
    if (!is_first) g->search_pause_ms = MIN(2 * g->search_pause_ms, LONGEST_PAUSE_MS);
    // Who plugs in one often plugs in the other.
    if (had_none && (g->lightbar.count || g->has_dial)) gadgets_search_soon(g);
}
