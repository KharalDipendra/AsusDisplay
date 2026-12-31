#include "update_view.h"
#include "base/text.h"
#include "desktop/links.h"
#include <stdio.h>

static Notice take_info(UpdateView *v, Event *e) {
    v->is_known = true;
    v->is_checking = false;
    v->info = e->update.info;
    arena_move(&v->arena, &e->arena);
    // Who asks wants to hear about it after all, and also that there is nothing new.
    bool by_hand = e->update.by_hand;
    if (by_hand && v->info.available) v->dismissed[0] = 0;
    if (!by_hand || v->info.available) return (Notice){0};
    return notice_done("AsusDisplay %s is up to date", v->info.current);
}

static Notice take_done(UpdateView *v, const UpdateOutcome *outcome) {
    if (outcome->restarting) {
        copy_text(v->progress, sizeof v->progress, outcome->message);
        v->is_restarting = true;
        return (Notice){0};
    }
    v->progress[0] = 0;
    if (outcome->url) open_url(outcome->url);
    return notice_done("%s", outcome->message);
}

Notice update_take(UpdateView *v, Event *e) {
    switch (e->kind) {
    case EVENT_UPDATE: return take_info(v, e);
    case EVENT_UPDATE_DONE: return take_done(v, &e->update_done);
    case EVENT_UPDATE_PROGRESS: copy_text(v->progress, sizeof v->progress, e->text); break;
    case EVENT_UPDATE_CHECK_FAILED:
        v->is_checking = false;
        return notice_error("Update check failed: %s", e->text);
    case EVENT_UPDATE_FAILED: v->progress[0] = 0; return notice_error("Update failed: %s", e->text);
    default: break;
    }
    return (Notice){0};
}

void update_release(UpdateView *v) {
    arena_release(&v->arena);
}

// ---- what a person does

void update_ask(UpdateView *v) {
    if (v->is_checking || v->progress[0]) return;
    v->is_checking = true;
    request_send((Request){.kind = REQUEST_CHECK_UPDATE, .check_update = {.by_hand = true}});
}

void update_install(UpdateView *v) {
    if (!v->is_known || v->progress[0]) return;
    snprintf(v->progress, sizeof v->progress, "Downloading %.100s…", v->info.tag);
    Request r = {.kind = REQUEST_INSTALL_UPDATE};
    r.install_update = update_copy(&r.arena, &v->info);
    request_send(r);
}

void update_dismiss(UpdateView *v) {
    if (v->is_known) copy_text(v->dismissed, sizeof v->dismissed, v->info.tag);
}

// ---- what a page wants to know

bool update_has_banner(const UpdateView *v) {
    return v->is_known && v->info.available && !str_eq(v->info.tag, v->dismissed);
}

bool update_installs_itself(const UpdateInfo *u) {
    return u->kind != INSTALL_PACKAGE_MANAGER && u->asset_url;
}
