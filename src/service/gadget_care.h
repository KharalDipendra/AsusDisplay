// The light bar and the ProArt dial while the app runs.
#pragma once
#include "desk.h"
#include "lightbar_care.h"
#include "shortcut_actions.h"

typedef struct {
    Desk *desk;
    LightbarCare lightbar;
    Hid dial;
    bool has_dial;
    // The app was told whether there are any.
    bool was_searched;
    // Until the next search. Few people own both gadgets, so it grows while none is found.
    u32 search_pause_ms;
} GadgetCare;

// Loads what is saved. Looks for no device: that takes a while, and the monitors come first.
void gadgets_open(GadgetCare *g, Desk *d);
void gadgets_close(GadgetCare *g);
// False when the request is not about them.
bool gadgets_request(GadgetCare *g, const Request *r);

bool gadgets_need_lightbar_rules(const GadgetCare *g);
// The rules in use look at the running programs.
bool gadgets_need_programs(const GadgetCare *g);
bool gadgets_need_search(const GadgetCare *g);
// `running` may be NULL when gadgets_need_programs() says no.
void gadgets_follow_rules(GadgetCare *g, const RunningApps *running);
// Looks for what is missing. The first call always tells the app about both, which waits for it;
// later ones only when something was found.
void gadgets_search(GadgetCare *g);
// Something was plugged in, or may have been: begins with the shortest pause again.
void gadgets_search_soon(GadgetCare *g);
// In the mode "OSD" the dial works the monitor's menu, and the computer has to pass on what is
// done with it.
void gadgets_read_dial(GadgetCare *g, ShortcutActions *menu);
