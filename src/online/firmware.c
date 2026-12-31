#include "firmware.h"
#include "base/buf.h"
#include "base/file.h"
#include "base/text.h"
#include "base/thread.h"
#include "bus/http.h"
#include <stdatomic.h>
#include <string.h>

enum { PROBE_TIMEOUT_S = 3, DOWNLOAD_TIMEOUT_S = 60 };

// ---- file names

static char *percent_encode(Arena *a, const char *s) {
    Buf b = {.arena = a};
    for (; *s; s++) {
        u8 c = (u8)*s;
        bool is_letter = to_lower(c) >= 'a' && to_lower(c) <= 'z';
        if (is_digit(c) || is_letter || strchr("-_.~", c))
            buf_putc(&b, (char)c);
        else
            buf_fmt(&b, "%%%02X", c);
    }
    return buf_str(&b);
}

char *firmware_url(Arena *a, const char *model, Firmware firmware) {
    char *name = percent_encode(a, str_trim(a, model));
    const char *mcu = firmware.mcu ? str_fmt(a, ".%u", firmware.mcu) : "";
    return str_fmt(a, "https://dlcdnets.asus.com/pub/ASUS/LCD%%20Monitors/%s/ASUS_%s_MCM%u%s.zip",
                   name, name, firmware.version, mcu);
}

// ---- candidates

enum {
    VERSIONS_AHEAD = 10,
    MCU_AHEAD = 20,
    MAX_CANDIDATES = VERSIONS_AHEAD * (MCU_AHEAD + 2) + MCU_AHEAD,
};

typedef struct {
    Arena *arena;
    const char *model;
    FirmwareFile *at;
    size_t count;
} Candidates;

static void add_candidate(Candidates *c, int version, int mcu) {
    if (version > UINT16_MAX || mcu > UINT16_MAX) return;
    Firmware firmware = {(u16)version, (u16)mcu};
    c->at[c->count++] = (FirmwareFile){firmware, firmware_url(c->arena, c->model, firmware)};
}

FirmwareFile *firmware_candidates(Arena *a, const char *model, Firmware installed, size_t *count) {
    Candidates c = {a, model, NEW_ARRAY(a, FirmwareFile, MAX_CANDIDATES), 0};
    // Monitors report old versions without the hundred that the file names have.
    int version = installed.version < 100 ? installed.version + 100 : installed.version;
    int mcu = installed.mcu;
    for (int ahead = VERSIONS_AHEAD; ahead >= 1; ahead--) {
        for (int mcu_ahead = MCU_AHEAD; mcu && mcu_ahead >= 0; mcu_ahead--)
            add_candidate(&c, version + ahead, mcu + mcu_ahead);
        add_candidate(&c, version + ahead, 0);
    }
    // The controller's version can go up on its own.
    for (int mcu_ahead = MCU_AHEAD; mcu && mcu_ahead >= 1; mcu_ahead--)
        add_candidate(&c, version, mcu + mcu_ahead);
    *count = c.count;
    return c.at;
}

// ---- asking the server

// Shared by the threads that search. `found` is the first file known to exist, or the number of
// files until there is one.
typedef struct {
    const FirmwareFile *files;
    atomic_size_t next, found;
} Search;

// Takes files in order until one exists. Those after a file another thread has found do not matter
// any more.
static void search_files(void *arg) {
    Search *s = arg;
    for (;;) {
        size_t i = atomic_fetch_add(&s->next, 1);
        if (i >= atomic_load(&s->found)) return;
        if (!http_exists(s->files[i].url, PROBE_TIMEOUT_S)) continue;
        size_t found = atomic_load(&s->found);
        while (i < found && !atomic_compare_exchange_weak(&s->found, &found, i)) {
        }
        return;
    }
}

static const FirmwareFile *first_that_exists(const FirmwareFile *files, size_t count) {
    enum { SEARCHERS = 6 }; // this thread is one of them
    Search s = {.files = files, .found = count};
    Thread threads[SEARCHERS - 1];
    size_t started = 0;
    while (started < COUNT(threads) && started + 1 < count
           && thread_start(&threads[started], search_files, &s))
        started++;
    search_files(&s);
    while (started)
        thread_join(threads[--started]);
    size_t found = atomic_load(&s.found);
    return found < count ? &files[found] : NULL;
}

FirmwareCheck firmware_check(Arena *a, const char *model, Firmware installed) {
    FirmwareCheck check = {.model = model, .installed = installed, .up_to_date = true};
    size_t count;
    const FirmwareFile *files = firmware_candidates(a, model, installed, &count);
    const FirmwareFile *newest = first_that_exists(files, count);
    if (!newest) return check;
    check.up_to_date = false;
    check.newest = newest->firmware;
    check.url = newest->url;
    return check;
}

static Json *number_or_null(Arena *a, u16 number) {
    return number ? json_new_int(a, number) : json_null(a);
}
Json *firmware_json(Arena *a, const FirmwareCheck *check, const char *installed_label) {
    Json *j = json_object(a);
    json_set(j, "model", json_new_str(a, check->model));
    json_set(j, "current_fw", json_new_int(a, check->installed.version));
    json_set(j, "current_fw_label", json_new_str(a, installed_label));
    json_set(j, "current_mcu", number_or_null(a, check->installed.mcu));
    json_set(j, "latest_fw", number_or_null(a, check->newest.version));
    json_set(j, "latest_mcu", number_or_null(a, check->newest.mcu));
    json_set(j, "download_url", json_new_str(a, check->url));
    json_set(j, "up_to_date", json_new_bool(a, check->up_to_date));
    return j;
}

// ---- downloading

static bool is_safe_file_name(const char *name) {
    if (!*name || str_eq(name, ".") || strstr(name, "..")) return false;
    if (strpbrk(name, "\\/:*?\"<>|")) return false;
    if (str_findi(name, "%2f") || str_findi(name, "%5c") || str_findi(name, "%2e%2e")) return false;
    for (const char *c = name; *c; c++)
        if ((u8)*c < 0x20 || *c == 0x7F) return false;
    return true;
}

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
    return http_download(url, path, DOWNLOAD_TIMEOUT_S, NULL, err) ? path : NULL;
}
