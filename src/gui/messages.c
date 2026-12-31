// The two queues between the app and its worker thread. See worker.h.
#include "worker.h"
#include "window.h"

// The list grows inside an arena. That wastes the smaller versions, which together are never larger than the current one.
#define GROW(arena, at, count, cap, T) do {                     \
        if ((count) < (cap)) break;                             \
        T *bigger = NEW_ARRAY(arena, T, (cap) ? (cap) * 2 : 32); \
        if (count) memcpy(bigger, at, (count) * sizeof(T));     \
        (at) = bigger;                                          \
        (cap) = (cap) ? (cap) * 2 : 32;                         \
    } while (0)

// ---------------------------------------------------------------- commands

static struct {
    Mutex lock;
    Cond arrived;
    Arena arena;
    Command *at;
    size_t count, cap;
    u32 last_seq;
    bool open;
} commands = {.lock = MUTEX_INIT, .arrived = COND_INIT};

void command_release(Command *c) {
    if (c->call) daemon_call_answer(c->call, NULL);
    c->call = NULL;
    arena_release(&c->arena);
}

void commands_open(void) {
    mutex_lock(&commands.lock);
    commands.open = true;
    mutex_unlock(&commands.lock);
}

void commands_close(void) {
    mutex_lock(&commands.lock);
    commands.open = false;
    for (size_t i = 0; i < commands.count; i++) command_release(&commands.at[i]);
    commands.at = NULL;
    commands.count = commands.cap = 0;
    arena_release(&commands.arena);
    mutex_unlock(&commands.lock);
}

static void take_out(size_t i) {
    commands.count--;
    memmove(&commands.at[i], &commands.at[i + 1], (commands.count - i) * sizeof *commands.at);
}

// Two commands with the same merge key do the same thing with another value, so only the later one counts.
typedef enum { MERGE_NOT, MERGE_WRITE, MERGE_BAR_FRONT, MERGE_BAR_RGB, MERGE_SETTINGS } Merge;

static bool is_relative(const Command *c) {
    const char *s = c->input;
    while (is_space((u8)*s)) s++;
    return *s == '+' || *s == '-' || str_eqi(s, "toggle") || str_eq(c->key, "osd") || str_eq(c->key, "gameplus-position")
        || str_eq(c->key, "reset");
}
static Merge merge_kind(const Command *c) {
    switch (c->kind) {
    case CMD_WRITE: return c->keep || is_relative(c) ? MERGE_NOT : MERGE_WRITE;
    case CMD_BAR_BRIGHTNESS: case CMD_BAR_FRONT: return MERGE_BAR_FRONT;
    case CMD_BAR_RGB: return MERGE_BAR_RGB;
    case CMD_SETTINGS: return MERGE_SETTINGS;
    default: return MERGE_NOT;
    }
}
static bool same_target(const Command *a, const Command *b) {
    Merge kind = merge_kind(a);
    if (kind == MERGE_NOT || kind != merge_kind(b)) return false;
    return kind != MERGE_WRITE || (a->monitor == b->monitor && str_eq(a->key, b->key));
}

// These change what other settings mean, so nothing may be moved across them.
static bool changes_everything(const char *key) {
    return str_eq(key, "mode") || str_eq(key, "color-space") || str_eq(key, "color-temp");
}
static bool is_barrier(const Command *c) {
    switch (c->kind) {
    case CMD_WRITE: return c->keep || is_relative(c) || changes_everything(c->key);
    case CMD_SHUTDOWN: case CMD_CLI: case CMD_DISCOVER: case CMD_LOAD: case CMD_KEEP_ALL: case CMD_REVERT_ALL:
    case CMD_REVERT_AND_QUIT: case CMD_COMPARE: case CMD_HOTKEY: case CMD_OSD_KEY: case CMD_STEP_BRIGHTNESS: case CMD_PROFILE_SAVE: case CMD_PROFILE_APPLY:
    case CMD_PROFILE_RESTORE: case CMD_BAR_REFRESH: case CMD_BAR_POWER: case CMD_BAR_PRESET_APPLY: case CMD_BAR_PRESET_SAVE:
    case CMD_BAR_PRESET_RESET: return true;
    default: return false;
    }
}

// Takes out the waiting command that `c` makes pointless.
static void drop_replaced(const Command *c) {
    if (merge_kind(c) == MERGE_NOT) return;
    for (size_t i = commands.count; i-- > 0;) {
        if (same_target(&commands.at[i], c)) {
            command_release(&commands.at[i]);
            take_out(i);
            return;
        }
        if (is_barrier(&commands.at[i]) || is_barrier(c)) return;
    }
}

// Several presses of "brighter" become one bigger step.
static bool add_to_last_step(Command *c) {
    if (c->kind != CMD_STEP_BRIGHTNESS || !commands.count) return false;
    Command *last = &commands.at[commands.count - 1];
    if (last->kind != CMD_STEP_BRIGHTNESS || last->monitor != c->monitor) return false;
    last->number = CLAMP(last->number + c->number, INT16_MIN, INT16_MAX);
    last->seq = c->seq;
    return true;
}

u32 commands_push(Command c) {
    mutex_lock(&commands.lock);
    if (!commands.open) {
        mutex_unlock(&commands.lock);
        command_release(&c);
        return 0;
    }
    c.seq = ++commands.last_seq;
    if (!add_to_last_step(&c)) {
        drop_replaced(&c);
        GROW(&commands.arena, commands.at, commands.count, commands.cap, Command);
        commands.at[commands.count++] = c;
    }
    cond_signal(&commands.arrived);
    mutex_unlock(&commands.lock);
    return c.seq;
}

void commands_wait(u32 timeout_ms) {
    mutex_lock(&commands.lock);
    if (!commands.count && timeout_ms) cond_wait(&commands.arrived, &commands.lock, timeout_ms);
    mutex_unlock(&commands.lock);
}

bool commands_pop(Command *out) {
    mutex_lock(&commands.lock);
    bool found = commands.count > 0;
    if (found) {
        *out = commands.at[0];
        take_out(0);
    }
    mutex_unlock(&commands.lock);
    return found;
}

bool commands_peek(Command *out) {
    mutex_lock(&commands.lock);
    bool found = commands.count > 0;
    if (found) *out = commands.at[0];
    mutex_unlock(&commands.lock);
    return found;
}

bool commands_pop_if(u32 seq, Command *out) {
    mutex_lock(&commands.lock);
    bool found = commands.count && commands.at[0].seq == seq;
    if (found) {
        *out = commands.at[0];
        take_out(0);
    }
    mutex_unlock(&commands.lock);
    return found;
}

static bool interrupts(const Command *c, size_t monitor) {
    if (c->kind == CMD_SHUTDOWN || c->kind == CMD_DISCOVER) return true;
    if (c->monitor != monitor) return false;
    if (c->kind == CMD_PROFILE_APPLY) return true;
    return c->kind == CMD_WRITE && !c->keep
        && (changes_everything(c->key) || str_eq(c->key, "blue-light") || str_eq(c->key, "reset"));
}
bool commands_interrupt(size_t monitor) {
    bool found = false;
    mutex_lock(&commands.lock);
    for (size_t i = 0; i < commands.count && !found; i++) found = interrupts(&commands.at[i], monitor);
    mutex_unlock(&commands.lock);
    return found;
}

bool commands_have_write(size_t monitor, const char *key) {
    bool found = false;
    mutex_lock(&commands.lock);
    for (size_t i = 0; i < commands.count && !found; i++) {
        const Command *c = &commands.at[i];
        if (c->monitor != monitor) continue;
        found = (c->kind == CMD_WRITE && !c->keep && str_eq(c->key, key))
             || (c->kind == CMD_STEP_BRIGHTNESS && str_eq(key, "brightness"));
    }
    mutex_unlock(&commands.lock);
    return found;
}

// ---------------------------------------------------------------- events

static struct {
    Mutex lock;
    Arena arena;
    WorkerEvent *at;
    size_t first, count, cap;  // `count` includes the ones before `first`, which are gone already
    bool open;
} events = {.lock = MUTEX_INIT};

void events_open(void) {
    mutex_lock(&events.lock);
    events.open = true;
    mutex_unlock(&events.lock);
}

void events_close(void) {
    mutex_lock(&events.lock);
    events.open = false;
    for (size_t i = events.first; i < events.count; i++) arena_release(&events.at[i].arena);
    events.at = NULL;
    events.first = events.count = events.cap = 0;
    arena_release(&events.arena);
    mutex_unlock(&events.lock);
}

void events_push(WorkerEvent e) {
    mutex_lock(&events.lock);
    bool open = events.open;
    if (open) {
        GROW(&events.arena, events.at, events.count, events.cap, WorkerEvent);
        events.at[events.count++] = e;
        desktop_wake();  // before unlocking: once events_close() is through, the desktop may be gone
    }
    mutex_unlock(&events.lock);
    if (!open) arena_release(&e.arena);
}

bool events_pop(WorkerEvent *out) {
    mutex_lock(&events.lock);
    bool found = events.first < events.count;
    if (found) *out = events.at[events.first++];
    if (events.first == events.count) events.first = events.count = 0;
    mutex_unlock(&events.lock);
    return found;
}

// ---------------------------------------------------------------- deep copies

#define COPY_ARRAY(arena, from, n, T) ((T *)copy_bytes(arena, from, (n) * sizeof(T)))
static void *copy_bytes(Arena *a, const void *from, size_t size) {
    void *copy = arena_alloc(a, size);
    if (size) memcpy(copy, from, size);
    return copy;
}

AppSync appsync_copy(Arena *a, const AppSync *c) {
    AppSync copy = *c;
    copy.monitor = str_dup(a, c->monitor);
    copy.rules = COPY_ARRAY(a, c->rules, c->rule_count, AppRule);
    for (AppRule *r = copy.rules; r < copy.rules + copy.rule_count; r++) {
        r->id = str_dup(a, r->id);
        r->name = str_dup(a, r->name);
        r->process = str_dup(a, r->process);
        r->profile = str_dup(a, r->profile);
        r->monitor = str_dup(a, r->monitor);
    }
    return copy;
}

Schedule schedule_copy(Arena *a, const Schedule *s) {
    Schedule copy = *s;
    copy.monitor = str_dup(a, s->monitor);
    copy.entries = COPY_ARRAY(a, s->entries, s->count, ScheduleEntry);
    for (ScheduleEntry *e = copy.entries; e < copy.entries + copy.count; e++) {
        e->id = str_dup(a, e->id);
        e->name = str_dup(a, e->name);
        e->profile = str_dup(a, e->profile);
    }
    return copy;
}

static ProfileValue *values_copy(Arena *a, const ProfileValue *from, size_t count) {
    ProfileValue *copy = COPY_ARRAY(a, from, count, ProfileValue);
    for (size_t i = 0; i < count; i++) copy[i].key = str_dup(a, copy[i].key);
    return copy;
}
Profile profile_copy(Arena *a, const Profile *p) {
    Profile copy = *p;
    copy.name = str_dup(a, p->name);
    copy.model = str_dup(a, p->model);
    copy.values = values_copy(a, p->values, p->value_count);
    copy.asus = values_copy(a, p->asus, p->asus_count);
    return copy;
}

LightbarConfig lightbar_config_copy(Arena *a, const LightbarConfig *c) {
    LightbarConfig copy = *c;
    copy.rules = COPY_ARRAY(a, c->rules, c->rule_count, LightbarAppRule);
    copy.slots = COPY_ARRAY(a, c->slots, c->slot_count, LightbarSlot);
    for (size_t i = 0; i < c->rule_count; i++) {
        copy.rules[i].process = str_dup(a, c->rules[i].process);
        copy.rules[i].preset = str_dup(a, c->rules[i].preset);
    }
    for (size_t i = 0; i < c->slot_count; i++) copy.slots[i].preset = str_dup(a, c->slots[i].preset);
    return copy;
}
LightbarPresets lightbar_presets_copy(Arena *a, const LightbarPresets *p) {
    LightbarPresets copy = {COPY_ARRAY(a, p->at, p->count, LightbarPreset), p->count};
    for (size_t i = 0; i < copy.count; i++) copy.at[i].name = str_dup(a, copy.at[i].name);
    return copy;
}
LightbarState lightbar_state_copy(Arena *a, const LightbarState *s) {
    LightbarState copy = *s;
    copy.path = str_dup(a, s->path);
    copy.serial = str_dup(a, s->serial);
    copy.model = str_dup(a, s->model);
    copy.firmware = str_dup(a, s->firmware);
    return copy;
}

UpdateInfo update_copy(Arena *a, const UpdateInfo *u) {
    UpdateInfo copy = *u;
    const char **strings[] = {&copy.current, &copy.latest, &copy.tag, &copy.release_url, &copy.notes,
                              &copy.asset_name, &copy.asset_url, &copy.sums_url};
    for (size_t i = 0; i < COUNT(strings); i++) *strings[i] = str_dup(a, *strings[i]);
    return copy;
}

ColorReport color_report_copy(Arena *a, const ColorReport *r) {
    ColorReport copy = *r;
    copy.model = str_dup(a, r->model);
    copy.serial = str_dup(a, r->serial);
    copy.date = str_dup(a, r->date);
    copy.color_meter = str_dup(a, r->color_meter);
    copy.delta_e = COPY_ARRAY(a, r->delta_e, r->delta_e_count, double);
    copy.gray_cct = COPY_ARRAY(a, r->gray_cct, r->gray_cct_count, u32);
    return copy;
}
