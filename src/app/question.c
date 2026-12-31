#include "question.h"
#include "base/text.h"
#include <stdio.h>

// What the button does, for the settings that need more than "Apply" to say it.
static const char *own_button(const Setting *s, const Choice *choice) {
    switch (s->id) {
    case SETTING_PIXEL_CLEANING: return "Start 6-min Cleaning";
    case SETTING_RESET: return "Reset Mode";
    case SETTING_POWER:
        if (choice && choice == choice_named(s, "off")) return "Power Off";
        if (choice && choice == choice_named(s, "standby")) return "Enter Standby";
        return "Apply Power Mode";
    default: return NULL;
    }
}

Question question_about(MonitorHandle monitor, const Setting *s, u16 value) {
    Question q = {.is_shown = true, .monitor = monitor, .id = s->id, .value = value};
    const Choice *choice = choice_with_value(s, value);
    const char *button = own_button(s, choice);
    copy_text(q.body, sizeof q.body, s->note ? s->note : "This can interrupt what's on screen.");
    if (choice)
        snprintf(q.title, sizeof q.title, "%s: %s?", s->label, choice->label);
    else
        snprintf(q.title, sizeof q.title, "%s?", s->label);
    if (button)
        copy_text(q.button, sizeof q.button, button);
    else if (choice)
        snprintf(q.button, sizeof q.button, "Apply %s", choice->label);
    else
        snprintf(q.button, sizeof q.button, "Run %s", s->label);
    return q;
}
