#include "caps.h"
#include "../base/json.h"
#include "../platform/platform.h"
#include "catalog.h"
#include <stdio.h>

// ---------------------------------------------------------------- parser

static bool hex_token(const char *s, size_t n, size_t max, u16 *out) {
    if (!n || n > max) return false;
    u32 v = 0;
    for (; n--; s++) {
        int c = to_lower((u8)*s);
        if (is_digit(c)) v = v << 4 | (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') v = v << 4 | (u32)(c - 'a' + 10);
        else return false;
    }
    *out = (u16)v;
    return true;
}
static size_t token_len(const char *p, const char *end) {
    const char *s = p;
    while (p < end && !is_space((u8)*p) && *p != '(' && *p != ')') p++;
    return (size_t)(p - s);
}
static const char *spaces(const char *p, const char *end) {
    while (p < end && is_space((u8)*p)) p++;
    return p;
}

// The text inside vcp(...), up to the matching bracket or the end of a truncated string.
static const char *vcp_section(const char *raw, const char **end) {
    const char *start = str_findi(raw, "vcp(");
    if (!start) return *end = raw;
    start += 4;
    int depth = 1;
    const char *p = start;
    for (; *p; p++) if (*p == '(') depth++; else if (*p == ')' && !--depth) break;
    *end = p;
    return start;
}

Caps caps_parse(Arena *a, const char *raw) {
    Caps c = {.raw = raw};
    const char *end, *p = vcp_section(raw, &end);
    u16 *pool = NEW_ARRAY(a, u16, (end - p) / 2 + 1), used = 0;  // a value takes at least two characters
    c.pool = pool;
    while (p < end) {
        if (is_space((u8)*p) || *p == '(' || *p == ')') { p++; continue; }
        size_t n = token_len(p, end);
        u16 code, value;
        bool known = hex_token(p, n, 2, &code);
        p = spaces(p + n, end);
        u16 start = used;
        if (p < end && *p == '(') {
            p++;
            if (!known) {  // skip the values of something that is not a code
                while (p < end && *p != ')') p++;
                if (p < end) p++;
                continue;
            }
            for (;;) {
                p = spaces(p, end);
                if (p >= end) break;
                if (*p == ')') { p++; break; }
                n = token_len(p, end);
                if (hex_token(p, n, 4, &value) && used < UINT16_MAX) pool[used++] = value;
                p += n;
                if (p < end && *p == '(') p++;
            }
        }
        if (!known) continue;
        c.present[code >> 6] |= 1ull << (code & 63);
        c.range[code].start = start;
        c.range[code].len = (u16)(used - start);
    }
    return c;
}

const u16 *caps_values(const Caps *c, u8 code, size_t *len) {
    bool has = caps_has(c, code);
    *len = has ? c->range[code].len : 0;
    return has ? c->pool + c->range[code].start : NULL;
}
bool caps_value(const Caps *c, u8 code, u16 value) {
    size_t n;
    const u16 *v = caps_values(c, code, &n);
    while (n--) if (*v++ == value) return true;
    return false;
}
size_t caps_count(const Caps *c) {
    size_t n = 0;
    for (int i = 0; i < 4; i++) n += (size_t)__builtin_popcountll(c->present[i]);
    return n;
}

bool caps_nits(const Caps *c, u16 *min_nits, u16 *div_nits) {
    size_t n;
    const u16 *v = caps_values(c, VCP_BRIGHTNESS, &n);
    if (n != 2) return false;
    *min_nits = v[0];
    *div_nits = v[1];
    return true;
}
void step_to_nits(u16 step, u16 max_step, u16 min_nits, u16 div_nits, char out[24]) {
    u32 div = MAX(min_nits, div_nits), div_step = div - min_nits + 1u;
    if (max_step && step >= max_step) { strcpy(out, "Max"); return; }
    u32 nits = step <= 1 ? min_nits : step <= div_step ? min_nits + step - 1u : div + (step - div_step) * 10;
    snprintf(out, 24, "%u nits", nits);
}

// ---------------------------------------------------------------- cache

static char *cache_path(Arena *a) { return path_join(a, config_dir(a), "caps_cache.json"); }
static Json *cache_read(Arena *a) {
    char *text = read_text(a, cache_path(a));
    Json *map = text ? json_parse(a, text, NULL) : NULL;
    return json_is(map, JSON_OBJECT) ? map : NULL;
}

char *caps_cache_key(Arena *a, const char *model, const char *serial) {
    char *m = str_trim(a, model);
    return !*m || str_eqi(m, "unknown") ? NULL : str_fmt(a, "%s::%s", m, serial ? str_trim(a, serial) : "");
}
char *caps_cache_load(Arena *a, const char *key, const u16 *firmware) {
    const Json *entry = json_get(cache_read(a), key);  // {"raw", "firmware"}, or just the string in files from old versions
    const char *raw = json_str(json_is(entry, JSON_STRING) ? entry : json_get(entry, "raw"), "");
    i64 cached = json_int(json_get(entry, "firmware"), -1);
    return is_blank(raw) || (cached >= 0 && firmware && cached != *firmware) ? NULL : str_dup(a, raw);
}
void caps_cache_save(const char *key, const char *raw, const u16 *firmware) {
    if (is_blank(raw)) return;
    Arena t = {0};
    Json *map = cache_read(&t);
    if (!map) map = json_object(&t);
    i64 fw = firmware ? *firmware : -1;
    const Json *old = json_get(map, key);
    if (!str_eq(json_str(json_get(old, "raw"), NULL), raw) || json_int(json_get(old, "firmware"), -1) != fw) {
        Json *entry = json_object(&t);
        json_set(entry, "raw", json_new_str(&t, raw));
        json_set(entry, "firmware", firmware ? json_new_int(&t, fw) : json_null(&t));
        json_set(map, key, entry);
        json_sort(map);
        write_json(cache_path(&t), map, NULL);
    }
    arena_release(&t);
}
void caps_cache_clear(void) {
    Arena t = {0};
    remove_file(cache_path(&t));
    arena_release(&t);
}

// ---------------------------------------------------------------- monitors that do not return the string

static const struct { const char *model, *caps; } FALLBACKS[] = {
    {"pg49wcd",
        "(prot(monitor)type(LCD)model(PG49WCD)cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A "
        "52 60(0F 11 1A) 62 72(50 78 96) 86(02 0B) 8A 8D(01 02) AC AE B2 B6 C6 C8 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A "
        "1E 1F 23 30 31) D6(01 05) DC(03 0B 0D 0E 11 12 13 14 20) DF E2(00 01 02 03 04 05) e3(07 08 09 0a 0b 0c) E4(00 01) E6(00 01) "
        "E8(01 02 03 04 05 06 07 08) E9(00 01) EA(00 01) EB(00 01) EC(00 06 07 08 09 0A 0B) EE(00 1E 28 32 3C 5A) EF(00 01 02 03 FF) "
        "F0(00 01 02 03 04) F2(01 02) F6(00 01 02) FC(87FF) FD(00FD) FF)mswhql(1)asset_eep(40)mccs_ver(2.5))"},
    {"pg34wcdm",
        "(prot(monitor)type(LCD)model(PG34WCDM)cmds(01 02 03 07 0C E3 F3)vcp(02 03 04 08 10 12 14(05 06 08 0B) 16 18 1A 52 60(0F 11 "
        "12 1A) 62 72(50 60 78 90 A0) 86(02 0B) 87 8D(01 02) CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 26 27) "
        "D6(01 05) DC(01 02 04 05 06 07 08 09 0A) DF E0(00 01 02 03 04 05) E1(00 01) E2(01 02 03) E3(00 01 02 03 04 05 06 07 08 09 "
        "0A 0B 0C) E4(00 01 02 03 04 05) E5(00 01 02 03) E6(00 01 02 03 04) E7(00 01) E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) "
        "EB(00 01 02 03 04 05 06 07) EC(00 01) EF F0(00 01) F2 F3(02 03) F4 F5 F6 F7 F8(00 02 04 08) F9(00 01 02 03) FA FB FC(849F) "
        "FD(00FD) FF) mswhql(1)mccs_ver(2.0)asset_eep(32)mpu_ver(01))"},
    {"pg32ucdm",
        "(prot(monitor)type(LCD)model(PG32UCDM)cmds(01 02 03 07 0C E3 F3)vcp(04 08 0B 0C 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A "
        "60(11 12 0F 1A) 72 87 8A CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) DC(01 02 04 05 "
        "06 07 08 09 0A) E1(00 01) E2(01 02 03) E3(07 08 09 0a 0b 0c) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6 E7(00 01) E8(01 02 "
        "03 04 05 06 07 08) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(00 01) EE EF F2 F3(01 02 03) F4(00 01 02 03 04 05) F5 F6 "
        "F7 F8(00 02 04 08) F9(00 01 02 03) FA FB FC(87FF) FD(00FD) FF)mswhql(1)asset_eep(40)mccs_ver(2.5))"},
    {"xg27acdng",
        "(prot(monitor)type(LCD)model(XG27ACDNG)cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A "
        "52 60(0F 11 12 1A) 62 72(50 64 78 8C A0) 86(02 0B) 8A 8D(01 02) AC AE B2 B6 C6 C8 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 "
        "12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) DC(01 02 04 05 06 07 08 09 0A) DF E1(00 01) E2(00 01 02 03) E3(00 07 08 09 0a 0b "
        "0c) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6(00 01 02 03 04) E7(00 01) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(01 "
        "FF) EE(00 01) EF(02 0A) F3(02 03 04) F4(00 01 02 03 04) F5 F6 F7 F8(00 02 04 08) F9 FA FB FC(019F) FD(7879) "
        "FF)mswhql(1)asset_eep(40)mccs_ver(2.5))"},
};
static const char PROART[] =
        "(prot(monitor) type(LCD)model(ProArtDisplay) cmds(01 02 03 07 0C F3) vcp(02 04 05 08 0B 0C 0F 10 12 14(04 05 08 0E 0F 11) "
        "16 18 1A 52 60(0F 11 15) 61(01 02 03) 62 6B(00 01) 6C 6E 70 72 82(00 01) 87 8A 90 AA(01 02 03 04) C0 C6 CC(01 02 03 04 05 "
        "06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 02 04 05) DD(00 01) E0 E1(00 01) E3(01 05 08 09 0A 0B 0E 14 16 "
        "17 1F 20) E4(00 01 02 03) E5(0503) E6 E7(00 02 06 60 61 62 63 70 71 72) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07 08 09 0A "
        "0B) EC(01 FF) EF F2 F4(00 01 02 03 04 05 09 0A FE) F5 F6 F7 F8 FB(01 02 03 04 08 09 0A 0B 0C 0E) FC(183D) FD(1A04) "
        "FF)mccs_ver(2.2)asset_eep(32)mpu(01)mswhql(1))";
static const char PROART_WITHOUT_V[] =
        "(prot(monitor) type(LCD)model(ProArtDisplay) cmds(01 02 03 07 0C F3) vcp(02 04 05 08 0B 0C 10 12 14(04 05 08 0E 0F) 16 18 "
        "1A 52 60(11 12 0F) 62 6C 6E 70 72 86(01 02 0B) 87(00 0A 14 1E 28 32 3C 46 50 5A 64) 8A 8D(01 02) 90 AC AE B6 C6 C8 CC(01 02 "
        "03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) DF DC(26 0D 27 28 25 24 21 20 0E 0F) E1(00 01) "
        "E3(01 05 08 09 0A 0B 0E 0F 10 11 12 16 17 1E) E4(00 01 02 03 04) E6 E7(00 01 02 60 61 62 63 70 71 72) E9 EA(00 01 02) EB(00 "
        "01 02 03 04 05 06 07) EC(00 FF) ED(00 01 02 03) EF F2 F3(01 02 03) F4(00 01 02 03 04 05) F5 F7 F8 F9 FB(01 02 03 04 06 07 "
        "08 09 0A 0B 0C 0E 0F) FC(081F) FD(1A05) FF)mccs_ver(2.2)asset_eep(32)mpu(01)mswhql(1))";

const char *caps_fallback(const char *model) {
    model = bare_model(model);
    for (size_t i = 0; i < COUNT(FALLBACKS); i++) if (model_is(model, FALLBACKS[i].model)) return FALLBACKS[i].caps;
    return product_line(model) == LINE_PROART ? str_findi(model, "v") ? PROART : PROART_WITHOUT_V : NULL;
}
