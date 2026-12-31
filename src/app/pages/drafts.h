// What a person has begun on a page and not finished: text that is typed but not added yet, and
// what a file dialog was opened for. The main loop owns it, so it lasts while the pages come and
// go.
#pragma once
#include "file_errand.h"
#include "rule_parts.h"
#include "ui/ui.h"

typedef struct {
    TextField name;
    // The format for "Export…": that of ASUS DisplayWidget Center, or our own.
    bool for_displaywidget;
} ProfileDraft;

typedef struct {
    u8 hour, minute;
    PickedTarget target;
} EntryDraft;

typedef struct {
    TextField process;
    PickedTarget target;
} RuleDraft;

typedef struct {
    TextField process;
    // Empty until one is picked: then it is the first of the list.
    char preset[128];
} LightbarDraft;

typedef struct {
    ProfileDraft profile;
    EntryDraft entry;
    RuleDraft rule;
    LightbarDraft lightbar;
    FileErrand errand;
} Drafts;

// 21:00 and brightness 40%: a time and a level that many will want.
#define DRAFTS_AT_START \
    ((Drafts){.entry = {.hour = 21, .target = {.kind = PICKED_BRIGHTNESS, .value = 40}}})
