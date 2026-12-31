#include "firmware.h"
#include "base/buf.h"
#include "base/file.h"
#include "base/text.h"
#include "base/thread.h"
#include "http.h"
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
    const char *calibration = firmware.calibration ? str_fmt(a, ".%u", firmware.calibration) : "";
    return str_fmt(a, "https://dlcdnets.asus.com/pub/ASUS/LCD%%20Monitors/%s/ASUS_%s_MCM%u%s.zip",
                   name, name, firmware.version, calibration);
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

static void add_candidate(Candidates *c, int version, int calibration) {
    if (version > UINT16_MAX || calibration > UINT16_MAX) return;
    Firmware firmware = {(u16)version, (u16)calibration};
    c->at[c->count++] = (FirmwareFile){firmware, firmware_url(c->arena, c->model, firmware)};
}

FirmwareFile *firmware_candidates(Arena *a, const char *model, Firmware installed, size_t *count) {
    Candidates c = {a, model, NEW_ARRAY(a, FirmwareFile, MAX_CANDIDATES), 0};
    // Monitors report old versions without the hundred that the file names have.
    int version = installed.version < 100 ? installed.version + 100 : installed.version;
    int calibration = installed.calibration;
    for (int ahead = VERSIONS_AHEAD; ahead >= 1; ahead--) {
        for (int more = MCU_AHEAD; calibration && more >= 0; more--)
            add_candidate(&c, version + ahead, calibration + more);
        add_candidate(&c, version + ahead, 0);
    }
    // The controller's version can go up on its own.
    for (int more = MCU_AHEAD; calibration && more >= 1; more--)
        add_candidate(&c, version, calibration + more);
    *count = c.count;
    return c.at;
}

// ---- asking the server

// How many files one thread asks for at a time. They share a connection, and the first answer costs
// more than all others.
enum { FILES_AT_ONCE = 8 };

// Shared by the threads that search. `found` is the first file known to exist, or the number of
// files until there is one.
typedef struct {
    const FirmwareFile *files;
    size_t count;
    atomic_size_t next, found;
    // Set by the first thread that got no answer, which also writes the reason.
    atomic_bool has_failed;
    Err reason;
} Search;

static void note_found(Search *s, size_t i) {
    size_t found = atomic_load(&s->found);
    while (i < found && !atomic_compare_exchange_weak(&s->found, &found, i)) {
    }
}

// Takes files in order until one exists or the server cannot be asked. Those after a file another
// thread has found do not matter any more.
static void search_files(void *arg) {
    Search *s = arg;
    for (;;) {
        size_t first = atomic_fetch_add(&s->next, FILES_AT_ONCE), i;
        if (first >= atomic_load(&s->found) || atomic_load(&s->has_failed)) return;
        const char *urls[FILES_AT_ONCE];
        size_t count = MIN(s->count - first, COUNT(urls));
        for (i = 0; i < count; i++)
            urls[i] = s->files[first + i].url;
        Err reason;
        switch (http_find(urls, count, PROBE_TIMEOUT_S, &i, &reason)) {
        case HTTP_NOT_THERE: break;
        case HTTP_FOUND: note_found(s, first + i); return;
        case HTTP_NO_ANSWER:
            if (!atomic_exchange(&s->has_failed, true)) s->reason = reason;
            return;
        }
    }
}

// Several threads look, and this one is one of them.
static void search(Search *s) {
    enum { SEARCHERS = 6 };
    Thread threads[SEARCHERS - 1];
    size_t started = 0;
    while (started < COUNT(threads) && (started + 1) * FILES_AT_ONCE < s->count
           && thread_start(&threads[started], search_files, s))
        started++;
    search_files(s);
    while (started)
        thread_join(threads[--started]);
}

bool firmware_check(Arena *a, const char *model, Firmware installed, FirmwareCheck *out, Err *err) {
    *out = (FirmwareCheck){.model = model, .installed = installed};
    Search s = {0};
    s.files = firmware_candidates(a, model, installed, &s.count);
    s.found = s.count;
    search(&s);
    size_t found = atomic_load(&s.found);
    if (found < s.count) {
        out->newest = s.files[found].firmware;
        out->url = s.files[found].url;
        return true;
    }
    // One file that nobody could ask for may be the newer one.
    if (s.has_failed) return fail(err, "%s", s.reason.msg);
    out->up_to_date = true;
    return true;
}

static Json *number_or_null(Arena *a, u16 number) {
    return number ? json_new_int(a, number) : json_null(a);
}
Json *firmware_json(Arena *a, const FirmwareCheck *check) {
    char label[12];
    firmware_label(check->installed.version, label);
    Json *j = json_object(a);
    json_set(j, "model", json_new_str(a, check->model));
    json_set(j, "current_fw", json_new_int(a, check->installed.version));
    json_set(j, "current_fw_label", json_new_str(a, label));
    json_set(j, "current_mcu", number_or_null(a, check->installed.calibration));
    json_set(j, "latest_fw", number_or_null(a, check->newest.version));
    json_set(j, "latest_mcu", number_or_null(a, check->newest.calibration));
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
