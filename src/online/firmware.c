#include "firmware.h"
#include "base/buf.h"
#include "base/file.h"
#include "base/text.h"
#include "base/thread.h"
#include "bus/http.h"
#include <stdatomic.h>
#include <string.h>

// ASUS publishes no list of versions. The file names follow a pattern, so the only way to find out
// is to ask for the next ones.

u16 firmware_normalize(u16 version) {
    return version < 100 ? (u16)(version + 100) : version;
}

static char *percent_encode(Arena *a, const char *s) {
    Buf b = {.arena = a};
    for (; *s; s++) {
        u8 c = (u8)*s;
        bool plain = is_digit(c) || (to_lower(c) >= 'a' && to_lower(c) <= 'z') || c == '-'
                     || c == '_' || c == '.' || c == '~';
        if (plain)
            buf_putc(&b, (char)c);
        else
            buf_fmt(&b, "%%%02X", c);
    }
    return buf_str(&b);
}

char *firmware_url(Arena *a, const char *model, u16 version, const u16 *mcu) {
    char *name = percent_encode(a, str_trim(a, model)),
         *mcu_part = mcu ? str_fmt(a, ".%u", *mcu) : "";
    return str_fmt(a, "https://dlcdnets.asus.com/pub/ASUS/LCD%%20Monitors/%s/ASUS_%s_MCM%u%s.zip",
                   name, name, version, mcu_part);
}

// ---- candidates

enum {
    VERSIONS_AHEAD = 10,
    MCU_AHEAD = 20,
    MAX_CANDIDATES = VERSIONS_AHEAD * (MCU_AHEAD + 2) + MCU_AHEAD
};

typedef struct {
    Arena *arena;
    const char *model;
    FirmwareCandidate *at;
    size_t count;
} Candidates;

static void add_candidate(Candidates *c, int version,
                          int mcu) { // mcu -1: a file without that number
    if (version > UINT16_MAX || mcu > UINT16_MAX) return;
    u16 mcu_value = mcu < 0 ? 0 : (u16)mcu;
    const char *url = firmware_url(c->arena, c->model, (u16)version, mcu < 0 ? NULL : &mcu_value);
    c->at[c->count++] = (FirmwareCandidate){(u16)version, mcu_value, mcu >= 0, url};
}

// Newest first, so the first file that exists is the newest version. ProArt monitors with a
// calibration controller have a second version number, and that can go up on its own.
FirmwareCandidate *firmware_candidates(Arena *a, const char *model, ProductLine line, u16 version,
                                       const u16 *mcu, size_t *count) {
    Candidates c = {a, model, NEW_ARRAY(a, FirmwareCandidate, MAX_CANDIDATES), 0};
    int base = firmware_normalize(version);
    bool with_mcu = line == LINE_PROART && mcu && *mcu;
    for (int ahead = VERSIONS_AHEAD; ahead >= 1; ahead--) {
        for (int mcu_ahead = MCU_AHEAD; with_mcu && mcu_ahead >= 0; mcu_ahead--)
            add_candidate(&c, base + ahead, *mcu + mcu_ahead);
        add_candidate(&c, base + ahead, -1);
    }
    for (int mcu_ahead = MCU_AHEAD; with_mcu && mcu_ahead >= 1; mcu_ahead--)
        add_candidate(&c, base, *mcu + mcu_ahead);
    *count = c.count;
    return c.at;
}

// ---- asking the server

typedef struct {
    const FirmwareCandidate *candidates;
    atomic_size_t next, found;
} Probe; // found: the count until there is one

// Takes candidates in order until one exists. Those after a file another thread has found do not
// matter any more.
static void probe_worker(void *arg) {
    Probe *p = arg;
    for (;;) {
        size_t i = atomic_fetch_add(&p->next, 1);
        if (i >= atomic_load(&p->found)) return;
        if (!http_exists(p->candidates[i].url, 3)) continue;
        size_t found = atomic_load(&p->found);
        while (i < found && !atomic_compare_exchange_weak(&p->found, &found, i)) {
        }
        return;
    }
}

static const FirmwareCandidate *find_newest(const FirmwareCandidate *candidates, size_t count) {
    enum { WORKERS = 6 }; // this thread is one of them
    Probe p = {.candidates = candidates, .found = count};
    Thread threads[WORKERS - 1];
    size_t started = 0;
    while (started < COUNT(threads) && started + 1 < count
           && thread_start(&threads[started], probe_worker, &p))
        started++;
    probe_worker(&p);
    while (started)
        thread_join(threads[--started]);
    size_t found = atomic_load(&p.found);
    return found < count ? &candidates[found] : NULL;
}

bool firmware_check(Arena *a, Monitor *m, FirmwareCheck *out, Err *err) {
    *out = (FirmwareCheck){.model = str_dup(a, m->model), .has_current = true};
    if (!monitor_firmware(m, &out->current))
        return fail(err, "couldn't read firmware version from %s", m->model);
    out->has_current_mcu = m->is_self_calibrating && monitor_mcu_firmware(m, &out->current_mcu);
    size_t count;
    const u16 *mcu = out->has_current_mcu ? &out->current_mcu : NULL;
    const FirmwareCandidate *candidates = firmware_candidates(a, m->model, m->line, out->current,
                                                              mcu, &count);
    const FirmwareCandidate *newest = find_newest(candidates, count);
    out->up_to_date = !newest;
    if (!newest) return true;
    out->has_latest = true;
    out->latest = newest->version;
    out->has_latest_mcu = newest->has_mcu;
    out->latest_mcu = newest->mcu;
    out->url = newest->url;
    return true;
}

Json *firmware_json(Arena *a, const FirmwareCheck *c) {
    char label[12];
    firmware_label(c->current, label);
    Json *j = json_object(a);
    json_set(j, "model", json_new_str(a, c->model));
    json_set(j, "current_fw", c->has_current ? json_new_int(a, c->current) : json_null(a));
    json_set(j, "current_fw_label", json_new_str(a, c->has_current ? label : NULL));
    json_set(j, "current_mcu", c->has_current_mcu ? json_new_int(a, c->current_mcu) : json_null(a));
    json_set(j, "latest_fw", c->has_latest ? json_new_int(a, c->latest) : json_null(a));
    json_set(j, "latest_mcu", c->has_latest_mcu ? json_new_int(a, c->latest_mcu) : json_null(a));
    json_set(j, "download_url", json_new_str(a, c->url));
    json_set(j, "up_to_date", json_new_bool(a, c->up_to_date));
    return j;
}

// ---- downloading

static bool is_safe_file_name(const char *name) {
    if (!*name || str_eq(name, ".") || strstr(name, "..") || strpbrk(name, "\\/:*?\"<>|"))
        return false;
    if (str_findi(name, "%2f") || str_findi(name, "%5c") || str_findi(name, "%2e%2e")) return false;
    for (const char *c = name; *c; c++)
        if ((u8)*c < 0x20 || *c == 0x7F) return false;
    return true;
}

// The last part of the address, without what follows ? or #. Refuses anything that could end up
// outside the chosen folder.
char *firmware_filename(Arena *a, const char *url, Err *err) {
    char *name = str_dupn(a, url, strcspn(url, "#?"));
    char *slash = strrchr(name, '/');
    if (slash) name = slash + 1;
    if (is_safe_file_name(name)) return name;
    fail(err, "unsafe firmware filename in URL: %s", url);
    return NULL;
}

char *firmware_download(Arena *a, const char *url, const char *dir, Err *err) {
    char *name = firmware_filename(a, url, err);
    if (!name) return NULL;
    char *path = path_join(a, dir, name);
    return http_download(url, path, 60, NULL, NULL, err) ? path : NULL;
}
