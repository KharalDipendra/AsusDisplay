// New versions of this program.
#pragma once
#include "notice.h"
#include "service/channel.h"

typedef struct {
    // `info` is filled in; whether there is a new version is in info.available.
    bool is_known;
    UpdateInfo info;
    bool is_checking;
    // What the installation is doing. Empty when there is none.
    char progress[160];
    // The new version is in place and starts as soon as this one has ended.
    bool is_restarting;
    // The version the person does not want to hear about again.
    char dismissed[64];
    Arena arena;
} UpdateView;

Notice update_take(UpdateView *v, Event *e);
void update_release(UpdateView *v);

void update_ask(UpdateView *v);
void update_install(UpdateView *v);
void update_dismiss(UpdateView *v);
// A newer version that was not dismissed.
bool update_has_banner(const UpdateView *v);
// If not, the person has to download it.
bool update_installs_itself(const UpdateInfo *u);
