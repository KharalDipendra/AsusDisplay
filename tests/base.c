// The ground everything stands on: memory, text, numbers, JSON, files, processes, threads.
#include "base/buf.h"
#include "base/clock.h"
#include "base/config.h"
#include "base/console.h"
#include "base/environment.h"
#include "base/fields.h"
#include "base/file.h"
#include "base/number.h"
#include "base/process.h"
#include "base/random.h"
#include "base/sha256.h"
#include "base/text.h"
#include "base/thread.h"
#include "base/utf16.h"
#include "base/utf8.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static int g_failed;
static Arena g_arena;
// Everything these tests write is in this folder.
static char *g_box;

static void check(bool ok, const char *what, const char *detail) {
    if (ok) return;
    err_fmt("FAILED: %s: %s\n", what, detail);
    g_failed++;
}
static void check_text(const char *got, const char *want, const char *what) {
    check(str_eq(got, want), what,
          str_fmt(&g_arena, "got \"%s\", expected \"%s\"", got ? got : "(null)",
                  want ? want : "(null)"));
}
static void check_number(i64 got, i64 want, const char *what) {
    check(got == want, what,
          str_fmt(&g_arena, "got %lld, expected %lld", (long long)got, (long long)want));
}

// ---- memory

static void test_arena(void) {
    Arena a = {0};
    char *kept = str_dup(&a, "kept");
    ArenaMark mark = arena_mark(&a);
    for (size_t size = 1; size < 300000; size = size * 3 + 1) {
        u8 *piece = arena_alloc(&a, size);
        check((uintptr_t)piece % 16 == 0, "arena", "not aligned");
        check(piece[0] == 0 && piece[size - 1] == 0, "arena", "not zeroed");
        memset(piece, 0xFF, size);
    }
    arena_rewind(&a, mark);
    const u8 *again = arena_alloc(&a, 1000);
    check(!again[0] && !again[999], "arena", "not zeroed when used again");
    check_text(kept, "kept", "what came before the mark");
    arena_reset(&a);
    check(a.head != NULL, "arena", "reset kept nothing");
    arena_release(&a);
    check(a.head == NULL, "arena", "release kept something");
}

// ---- errors

static void test_errors(void) {
    Err err;
    check(!fail(NULL, "nobody asks"), "error", "true");
    fail(&err, "%s", "first");
    fail(&err, "%s, then %d", err.msg, 2);
    check_text(err.msg, "first, then 2", "error made from itself");
    fail_context(&err, "file %s", "x");
    check_text(err.msg, "file x: first, then 2", "error with context");
    fail_system(&err, "x", 2);
    check(str_starts(err.msg, "x: ") && str_ends(err.msg, " (os error 2)"), "error of the system",
          err.msg);
    fail_system(&err, NULL, 2);
    check(!str_starts(err.msg, ":") && str_ends(err.msg, " (os error 2)"), "error of the system",
          err.msg);
#ifndef _WIN32
    check_text(err.msg, "No such file or directory (os error 2)", "error of the system");
#endif
}

// ---- text

static void test_text(void) {
    Arena *a = &g_arena;
    check_text(str_trim(a, " \t a b\r\n"), "a b", "trim");
    check_text(str_trim(a, "  "), "", "trim nothing");
    check_text(str_lower(a, "ABC É z"), "abc É z", "lower");
    check_text(str_replace(a, "a-b--c", "-", "+-"), "a+-b+-+-c", "replace");
    check_text(str_replace(a, "abc", "", "x"), "abc", "replace nothing");
    check(str_dup(a, NULL) == NULL && str_eq(NULL, NULL) && !str_eq("", NULL), "NULL", "differs");
    check(str_eqi("Ab", "aB") && !str_eqi("ab", "abc") && !str_eqi(NULL, ""), "eqi", "wrong");
    check(str_cmpi("a", "B") < 0 && str_cmpi("b", "A") > 0 && !str_cmpi("x", "X"), "cmpi", "wrong");
    check(str_starts("abc", "ab") && !str_starts("a", "ab") && str_startsi("ABc", "ab"), "starts",
          "wrong");
    check(str_ends("abc", "bc") && !str_ends("c", "bc") && str_endsi("aBC", "bc"), "ends", "wrong");
    check_text(str_findi("one TWO two", "two"), "TWO two", "findi");
    check(!str_findi("abc", "") && !str_findi("abc", "d"), "findi", "found nothing");
    check(str_is(" On\n", "on") && !str_is("one", "on") && !str_is("", "on"), "is", "wrong");
    check(is_blank(NULL) && is_blank(" \n") && !is_blank(" x"), "blank", "wrong");
    check(hex_digit('9') == 9 && hex_digit('f') == 15 && hex_digit('A') == 10 && hex_digit('g') < 0
              && hex_digit('/') < 0 && hex_digit('`') < 0,
          "hex digit", "wrong");
}

static void test_growing_text(void) {
    Buf b = {.arena = &g_arena};
    check_text(buf_str(&b), "", "empty text");
    char wide[301];
    memset(wide, 'w', 300);
    wide[300] = 0;
    for (int i = 0; i < 50; i++) {
        buf_fmt(&b, "%d", i % 10);
        buf_fmt(&b, "%s", wide);
        buf_putc(&b, ',');
    }
    check_number((i64)b.len, 50 * 302, "length of a growing text");
    check_number((i64)strlen(buf_str(&b)), 50 * 302, "a growing text");
    b.len = 0;
    check_text(buf_str(&b), "", "text that is started again");
}

static void test_lists(void) {
    StrList l = str_split(&g_arena, "c,,a,b", ',');
    check_number((i64)l.len, 4, "pieces");
    list_sort(&l);
    check_text(list_join(&g_arena, &l, "|"), "|a|b|c", "sorted and joined");
    check(list_has(&l, "b") && !list_has(&l, "d"), "list", "has the wrong things");
    check_number((i64)str_split(&g_arena, "", ',').len, 1, "pieces of nothing");
    StrList many = {.arena = &g_arena};
    for (int i = 0; i < 100; i++)
        list_push(&many, str_fmt(&g_arena, "%d", i));
    check(many.len == 100 && str_eq(many.at[0], "0") && str_eq(many.at[99], "99"), "list",
          "lost something while growing");
}

// Every character there is, and that nothing else is taken for one.
static void test_utf8(void) {
    for (u32 character = 1; character < 0x110000; character++) {
        if (character >= 0xD800 && character < 0xE000) continue;
        char text[5] = {0};
        int len = utf8_put(text, character);
        const char *at = text;
        if (utf8_next(&at) == character && at == text + len) continue;
        check(false, "character", str_fmt(&g_arena, "U+%04X", character));
        return;
    }
    static const struct {
        const char *text, *clean;
    } bad[] = {
        // Too long for its value, half a pair, beyond the last one, cut short, never a first byte.
        {"\xC0\x80", "\uFFFD\uFFFD"},
        {"\xE0\x80\x80", "\uFFFD\uFFFD\uFFFD"},
        {"\xF0\x80\x80\x80", "\uFFFD\uFFFD\uFFFD\uFFFD"},
        {"\xED\xA0\x80", "\uFFFD\uFFFD\uFFFD"},
        {"\xF4\x90\x80\x80", "\uFFFD\uFFFD\uFFFD\uFFFD"},
        {"a\xE2\x82", "a\uFFFD\uFFFD"},
        {"\xE2\x82z", "\uFFFD\uFFFDz"},
        {"\xFF\x80", "\uFFFD\uFFFD"},
    };
    for (size_t i = 0; i < COUNT(bad); i++) {
        Bytes bytes = {(u8 *)bad[i].text, strlen(bad[i].text)};
        check(!utf8_valid(&bytes), "bad UTF-8", "was taken for good");
        check_text(utf8_clean(&g_arena, bytes.ptr, bytes.len), bad[i].clean, "bad UTF-8");
    }
    Bytes good = {(u8 *)"é\uFFFD€", 8}, with_nul = {(u8 *)"a\0b", 3};
    check(utf8_valid(&good) && !utf8_valid(&with_nul), "valid UTF-8", "wrong");
    check_number((i64)utf8_len("aé€😀"), 4, "characters");
}

static void test_copy_text(void) {
    static const char *const cuts[] = {"", "", "é", "é", "é", "é€", "é€"};
    for (size_t cap = 1; cap <= COUNT(cuts); cap++) {
        char text[8];
        copy_text(text, cap, "é€😀");
        check_text(text, cuts[cap - 1], "cut text");
    }
    char text[4];
    copy_text(text, sizeof text, "\x80\x80\x80\x80\x80");
    check_number((i64)strlen(text), 3, "cut text that is no UTF-8");
}

// ---- numbers

static void test_parse_number(void) {
    static const struct {
        const char *text;
        bool ok;
        i64 value;
    } numbers[] = {
        {"0", true, 0},
        {" 42 ", true, 42},
        {"-7", true, -7},
        {"007", true, 7},
        {"0x1F", true, 31},
        {"0Xff", true, 255},
        {"9223372036854775807", true, INT64_MAX},
        {"-9223372036854775808", true, INT64_MIN},
        {"0x7FFFFFFFFFFFFFFF", true, INT64_MAX},
        {"9223372036854775808", false, 0},
        {"-9223372036854775809", false, 0},
        {"0x8000000000000000", false, 0},
        {"99999999999999999999999", false, 0},
        {"", false, 0},
        {"-", false, 0},
        {"0x", false, 0},
        {"-0x1", false, 0},
        {"+1", false, 0},
        {"1a", false, 0},
        {"1 2", false, 0},
        {"1.5", false, 0},
    };
    for (size_t i = 0; i < COUNT(numbers); i++) {
        i64 value = 0;
        check(parse_number(numbers[i].text, &value) == numbers[i].ok, "number", numbers[i].text);
        check_number(value, numbers[i].value, numbers[i].text);
    }
}

static void test_parse_bool(void) {
    bool value = false;
    check(parse_bool(" ON ", &value) && value, "bool", "on");
    check(parse_bool("No", &value) && !value, "bool", "no");
    check(!parse_bool("", &value) && !parse_bool("2", &value) && !parse_bool("onn", &value), "bool",
          "took something else");
}

// The quick way must give the very same number as strtod().
static void test_read_double(void) {
    static const char *const numbers[] = {"0",
                                          "-0",
                                          "-0.0",
                                          "0.4124",
                                          "6505",
                                          "0.1",
                                          "123456789012345",
                                          "1234567890123456",
                                          "0.123456789012345678",
                                          "9007199254740993",
                                          "1.",
                                          ".5",
                                          "1.5e3x",
                                          "0x10",
                                          "1..2",
                                          "-",
                                          "",
                                          "+1",
                                          "nan",
                                          "inf",
                                          "1e5",
                                          "0.000000000000001",
                                          "99999.9999999999"};
    for (size_t i = 0; i < COUNT(numbers); i++) {
        char *end, *wanted_end;
        double got = read_double(numbers[i], &end), wanted = strtod(numbers[i], &wanted_end);
        check(end == wanted_end && (memcmp(&got, &wanted, sizeof got) == 0 || got != got), "number",
              numbers[i]);
    }
}

// ---- JSON

// What is wrong and where, in the words of serde_json, which 1.2.x used: people may have looked
// them up.
static void test_json_errors(void) {
    static const struct {
        const char *text, *problem;
    } bad[] = {
        {"", "EOF while parsing a value at line 1 column 0"},
        {"\n\n", "EOF while parsing a value at line 3 column 0"},
        {"tru", "EOF while parsing a value at line 1 column 3"},
        {"-", "EOF while parsing a value at line 1 column 1"},
        {"1.", "EOF while parsing a value at line 1 column 2"},
        {"{\"a\":1,", "EOF while parsing a value at line 1 column 7"},
        {"[1", "EOF while parsing a list at line 1 column 2"},
        {"{\"a\"", "EOF while parsing an object at line 1 column 4"},
        {"\"abc", "EOF while parsing a string at line 1 column 4"},
        {"\"a\\u12\"", "EOF while parsing a string at line 1 column 7"},
        {"[1,]", "trailing comma at line 1 column 4"},
        {"{\"a\":1,}", "trailing comma at line 1 column 8"},
        {"[1 2]", "expected `,` or `]` at line 1 column 4"},
        {"[\n1,\n2\n3]", "expected `,` or `]` at line 4 column 1"},
        {"{\"a\":1]", "expected `,` or `}` at line 1 column 7"},
        {"{a:1}", "key must be a string at line 1 column 2"},
        {"+1", "expected value at line 1 column 1"},
        {"{\"a\"::1}", "expected value at line 1 column 6"},
        {"[é]", "expected value at line 1 column 2"},
        {"01", "invalid number at line 1 column 2"},
        {"1e999", "number out of range at line 1 column 5"},
        {"truex", "trailing characters at line 1 column 5"},
        {"[1]\nx", "trailing characters at line 2 column 1"},
        {"\"é\\q\"", "invalid escape at line 1 column 5"},
        {"\"\\u12g4\"", "invalid escape at line 1 column 7"},
        {"\"\\ud800\"", "unexpected end of hex escape at line 1 column 8"},
        {"\"\\udc00\"", "lone leading surrogate in hex escape at line 1 column 7"},
        {"\"a\nb\"",
         "control character (\\u0000-\\u001F) found while parsing a string at line 2 column 0"},
    };
    Err err;
    for (size_t i = 0; i < COUNT(bad); i++) {
        check(!json_parse(&g_arena, bad[i].text, &err), "json", bad[i].text);
        check_text(err.msg, bad[i].problem, bad[i].text);
    }
    char deep[129] = {0};
    memset(deep, '[', 128);
    check(!json_parse(&g_arena, deep, &err), "json", "accepted 128 levels");
    check_text(err.msg, "recursion limit exceeded at line 1 column 128", "128 levels");
}

static void test_json_tree(void) {
    static const char TEXT[] =
        "{\"b\":[1,-2.5,1e300,true,null,\"\\\"\\\\\\n\\u0001é\"],\"a\":{},\"c\":[]}";
    Json *j = json_parse(&g_arena, TEXT, NULL);
    check_text(json_text(&g_arena, j, false), str_replace(&g_arena, TEXT, "1e300", "1e+300"),
               "read and printed");
    Json *copy = json_copy(&g_arena, j);
    json_sort(copy);
    json_set(copy, "a", json_new_int(&g_arena, 1));
    json_set(copy, "c", json_new_str(&g_arena, NULL));
    json_set(copy, "d", json_new_bool(&g_arena, false));
    json_set(copy, "b", json_new_double(&g_arena, 3));
    check_text(json_text(&g_arena, copy, false), "{\"a\":1,\"b\":3.0,\"c\":null,\"d\":false}",
               "sorted and changed");
    check_number(copy->count, 4, "members");
    check_number(j->count, 3, "members of the original");
    check(json_get(json_get(NULL, "x"), "y") == NULL && json_int(NULL, 5) == 5, "no JSON",
          "is something");
    check(json_double(json_get(copy, "a"), 0) == 1 && json_int(json_get(copy, "b"), 9) == 9,
          "kinds", "mixed up");
}

static void test_json_strings(void) {
    static const struct {
        const char *json, *text;
    } strings[] = {
        {"\"\"", ""},
        {"\"a\\\"\\\\\\/\\b\\f\\n\\r\\tz\"", "a\"\\/\b\f\n\r\tz"},
        {"\"\\u00e9 \\u20AC\"", "é €"},
        {"\"\\ud83d\\ude00!\"", "😀!"},
        {"\"x\\u0000y\"", "x\uFFFDy"},
    };
    for (size_t i = 0; i < COUNT(strings); i++)
        check_text(json_str(json_parse(&g_arena, strings[i].json, NULL), NULL), strings[i].text,
                   strings[i].json);
}

static void test_json_numbers(void) {
    static const struct {
        double number;
        const char *text;
    } printed[] = {
        {0.0, "0.0"},
        {-0.0, "-0.0"},
        {1.0, "1.0"},
        {0.1, "0.1"},
        {1e15, "1000000000000000.0"},
        {1e16, "1e+16"},
        {0.00001, "0.00001"},
        {1.5e-7, "1.5e-7"},
        {1.0 / 3, "0.3333333333333333"},
        {123.456, "123.456"},
    };
    for (size_t i = 0; i < COUNT(printed); i++)
        check_text(json_text(&g_arena, json_new_double(&g_arena, printed[i].number), false),
                   printed[i].text, "printed number");
    const Json *big = json_parse(&g_arena, "9223372036854775808", NULL);
    check(json_is(big, JSON_DOUBLE), "number beyond 64 bits", "is no double");
    check(json_int(json_parse(&g_arena, "-9223372036854775808", NULL), 0) == INT64_MIN,
          "lowest number", "lost");
}

static void test_fields(void) {
    static const char *const WORDS[] = {"off", "on"};
    const Json *j = json_parse(&g_arena,
                               "{\"yes\":true,\"n\":7,\"s\":\"on\",\"l\":[1],\"none\":null}", NULL);
    Fields f = fields_of(j);
    check(field_bool(&f, "yes") && field_int(&f, "n", 0, 7) == 7 && str_eq(field_str(&f, "s"), "on")
              && field_choice(&f, "s", WORDS, 2) == 1 && field_list(&f, "l")->count == 1,
          "fields", "read wrong");
    check(field_bool_or(&f, "x", true) && field_int_or(&f, "x", 0, 9, 5) == 5
              && !field_list_or_none(&f, "x") && !field_optional_str(&f, "none")
              && field_optional_u16(&f, "x") == -1 && field_optional_u16(&f, "n") == 7,
          "missing fields", "read wrong");
    check(f.ok, "fields", "refused");
    field_int(&f, "n", 0, 6);
    check(!f.ok, "number out of range", "accepted");
    f = fields_of(j);
    field_bool_or(&f, "n", false);
    check(!f.ok, "field of another kind", "accepted");
    f = fields_of(j);
    field_choice(&f, "s", WORDS, 1);
    check(!f.ok, "unknown word", "accepted");
    check(!fields_of(field_list(&f, "l")).ok, "a list", "taken for an object");
}

// ---- SHA-256

static void test_sha256(void) {
    static const struct {
        const char *text, *hash;
    } known[] = {
        {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
        {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
         "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
    };
    char hash[65], other[65];
    for (size_t i = 0; i < COUNT(known); i++) {
        Sha256 h;
        sha256_init(&h);
        sha256_add(&h, known[i].text, strlen(known[i].text));
        sha256_hex(&h, hash);
        check_text(hash, known[i].hash, "SHA-256");
    }
    // In pieces of any size, and with or without the processor's instructions.
    u8 data[1000];
    for (size_t i = 0; i < sizeof data; i++)
        data[i] = (u8)(i * 7);
    for (size_t size = 0; size <= sizeof data; size += 37) {
        Sha256 whole, pieces;
        sha256_init(&whole);
        sha256_init(&pieces);
        pieces.use_instructions = false;
        sha256_add(&whole, data, size);
        for (size_t at = 0, step = 1; at < size; at += step, step = step * 2 + 1)
            sha256_add(&pieces, data + at, MIN(step, size - at));
        sha256_hex(&whole, hash);
        sha256_hex(&pieces, other);
        check_text(hash, other, "SHA-256 in pieces");
    }
}

// ---- files and folders

static char *in_box(const char *name) {
    return path_join(&g_arena, g_box, name);
}

#ifdef _WIN32
static const char *const CONFIG_BASE = "APPDATA", *const CONFIG_HOME = "USERPROFILE";
static void set_variable(const char *name, const char *value) {
    SetEnvironmentVariableW(utf16(&g_arena, name), value ? utf16(&g_arena, value) : NULL);
}
static void remove_tree(const char *path) {
    StrList names = list_dir(&g_arena, path);
    for (size_t i = 0; i < names.len; i++) {
        char *entry = path_join(&g_arena, path, names.at[i]);
        if (path_is_dir(entry))
            remove_tree(entry);
        else
            remove_file(entry);
    }
    RemoveDirectoryW(wide_path(&g_arena, path));
}
#else
static const char *const CONFIG_BASE = "XDG_CONFIG_HOME", *const CONFIG_HOME = "HOME";
static void set_variable(const char *name, const char *value) {
    if (value)
        setenv(name, value, 1);
    else
        unsetenv(name);
}
static void remove_tree(const char *path) {
    proc_run(&g_arena, (const char *[]){"/bin/rm", "-r", "--", path, NULL}, 10000);
}
#endif

static bool make_box(void) {
    u32 number;
    random_bytes(&number, sizeof number);
    g_box = path_join(&g_arena, temp_dir(&g_arena),
                      str_fmt(&g_arena, "asusdisplay-test-%08x", number));
    return !path_exists(g_box) && make_dirs(g_box, NULL);
}

static void test_config_dir(void) {
    set_variable(CONFIG_BASE, in_box("config é"));
    check_text(config_dir(&g_arena), path_join(&g_arena, in_box("config é"), "asusdisplay"),
               "config folder");
    check(path_is_dir(config_dir(&g_arena)), "config folder", "not created");
    set_variable(CONFIG_BASE, "");
    set_variable(CONFIG_HOME, in_box("home"));
    check_text(config_dir(&g_arena),
               path_join(&g_arena, path_join(&g_arena, in_box("home"), ".config"), "asusdisplay"),
               "config folder in the home folder");
    check(path_is_dir(config_dir(&g_arena)), "config folder in the home folder", "not created");
    set_variable(CONFIG_BASE, in_box("config"));
}

static void test_json_files(void) {
    static const struct {
        const char *text;
        size_t len;
        bool ok;
    } files[] = {
        {"{\"a\":1}", 7, true},
        {"[1,2]\n\n", 7, true},
        {"{\"a\":\"\xEF\xBF\xBD\"}", 11, true},
        {"{\"a\":1", 6, false},
        {"", 0, false},
        {"{\"a\":\"\xFF\"}", 9, false},
        {"{\"a\":1}\0", 8, false},
        {"\xEF\xBB\xBF{}", 5, false},
    };
    Err err = {0};
    for (size_t i = 0; i < COUNT(files); i++) {
        write_bytes(config_path(&g_arena, "file.json"), files[i].text, files[i].len, NULL);
        check((load_json(&g_arena, "file.json") != NULL) == files[i].ok, "settings file",
              files[i].text);
    }
    check(!load_json(&g_arena, "none.json"), "settings file", "one that does not exist was read");

    Json *j = json_parse(&g_arena, "{\"b\":[1,2.5,\"é\"],\"a\":{}}", NULL);
    check(save_json("saved.json", j, &err), "save", err.msg);
    check_text(read_text(&g_arena, config_path(&g_arena, "saved.json")),
               "{\n  \"b\": [\n    1,\n    2.5,\n    \"é\"\n  ],\n  \"a\": {}\n}", "saved text");
    check_text(json_text(&g_arena, load_json(&g_arena, "saved.json"), false),
               "{\"b\":[1,2.5,\"é\"],\"a\":{}}", "saved and loaded");
    check(write_json(in_box("new/folder/file.json"), j, &err), "write into a new folder", err.msg);
    check(!write_json(path_join(&g_arena, config_path(&g_arena, "saved.json"), "x.json"), j, &err),
          "write", "a file was used as a folder");
    check(str_starts(err.msg, config_path(&g_arena, "saved.json")), "reason names the folder",
          err.msg);
}

// The settings people have must survive whatever happens while they are written: the old file stays
// until the new one is complete.
static void test_replacing_files(void) {
    const char *path = in_box("replaced.json");
    Json *before = json_parse(&g_arena, "{\"a\":1}", NULL),
         *after = json_parse(&g_arena, "{\"a\":2}", NULL);
    Err err = {0};
    check(write_json(path, before, &err) && write_json(path, after, &err), "write twice", err.msg);
    check_text(read_text(&g_arena, path), "{\n  \"a\": 2\n}", "written twice");
#ifndef _WIN32
    const char *link_path = in_box("link.json");
    struct stat old_file, new_file;
    chmod(path, 0600);
    check(stat(path, &old_file) == 0 && symlink(path, link_path) == 0, "link", "not made");
    check(write_json(link_path, before, &err), "write through a link", err.msg);
    check(lstat(link_path, &new_file) == 0 && S_ISLNK(new_file.st_mode), "write through a link",
          "the link is gone");
    check_text(read_text(&g_arena, path), "{\n  \"a\": 1\n}", "written through a link");
    check(stat(path, &new_file) == 0 && new_file.st_ino != old_file.st_ino, "replace",
          "the old file was written over");
    check((new_file.st_mode & 0777) == 0600, "replace", "others may read the file now");
    char longest[251] = {0};
    memset(longest, 'x', sizeof longest - 1);
    for (int i = 0; i < 2; i++)
        check(write_json(in_box(longest), after, &err), "write to a long name", err.msg);
    check(write_json("/dev/null", after, &err) && !path_is_file("/dev/null"), "write to a device",
          err.msg);
#endif
    StrList names = list_dir(&g_arena, g_box);
    for (size_t i = 0; i < names.len; i++)
        check(!str_ends(names.at[i], ".tmp"), "left behind", names.at[i]);
}

// Windows takes a path of more than 260 characters only in a form of its own.
static void test_long_path(void) {
    enum { NAME = 120 };
    char name[NAME + 1];
    memset(name, 'n', NAME);
    name[NAME] = 0;
    char *folder = path_join(&g_arena, g_box, name),
         *file = path_join(&g_arena, path_join(&g_arena, folder, "."), name);
    char *deep = path_join(&g_arena, folder, str_fmt(&g_arena, "%s%s", name, name + NAME / 2));
    Err err = {0};
    check(make_dirs(folder, &err) && write_text(file, "one", &err) && rename_file(file, deep),
          "long path", err.msg);
    check_text(read_text(&g_arena, deep), "one", "file with a long path");
    check(path_is_file(deep) && remove_file(deep) && !path_exists(deep), "long path",
          "not removed");

    char *inner = path_join(&g_arena, path_join(&g_arena, folder, name), name);
    check(make_dirs(inner, &err) && make_dirs(inner, &err) && path_is_dir(inner),
          "folder with a long path", err.msg);
    check(write_text(path_join(&g_arena, inner, "file"), "two", &err),
          "file in a folder with a long path", err.msg);
    StrList names = list_dir(&g_arena, inner);
    check(names.len == 1 && str_eq(names.at[0], "file"), "folder with a long path",
          "its file is not listed");
}

static void test_make_dirs(void) {
    Err err = {0};
    check(make_dirs(in_box("a/b/c/"), &err) && path_is_dir(in_box("a/b/c")),
          "folders with a slash at the end", err.msg);
    check(write_text(in_box("file"), "", &err), "file", err.msg);
    check(!make_dirs(in_box("file"), NULL) && !make_dirs(in_box("file/a/b"), &err), "folders",
          "made below a file");
    check(str_starts(err.msg, in_box("file/a/b: ")), "folders below a file", err.msg);
}

// ---- child processes

#ifdef _WIN32
static const char *const HELLO[] = {"cmd", "/c", "echo hello&exit 3", NULL},
                         *const LASTING[] = {"cmd", "/c", "ping -n 6 127.0.0.1", NULL};
static const char *const HELLO_OUT = "hello\r\n";
#else
static const char *const HELLO[] = {"sh", "-c", "echo hello; exit 3", NULL}, *const LASTING[] = {
                                                                                 "sh", "-c",
                                                                                 "sleep 5; true",
                                                                                 NULL};
static const char *const HELLO_OUT = "hello\n";
#endif

// Started again by the test below, this program prints its arguments and a text larger than the
// buffer of stdout.
enum { MANY = 30000 };
static int print_arguments(const char *const *arguments, int count) {
    for (int i = 1; i < count; i++)
        out_fmt("[%s]", arguments[i]);
    for (int i = 0; i < MANY; i++)
        out_puts("€");
    return out_flush() ? 0 : 1;
}

static void test_arguments_and_output(void) {
    ProcResult r = proc_run(&g_arena,
                            (const char *[]){exe_path(&g_arena), "plain", "", "two words", "é€😀",
                                             "a\"b", "c:\\x y\\", "\\\"", "back\\slash", NULL},
                            20000);
    static const char WANT[] = "[plain][][two words][é€😀][a\"b][c:\\x y\\][\\\"][back\\slash]";
    check_number(r.code, 0, "this program run by itself");
    check_text(str_dupn(&g_arena, r.out, MIN(strlen(r.out), strlen(WANT))), WANT, "arguments");
    check_number((i64)strlen(r.out), (i64)strlen(WANT) + 3 * MANY, "length of a long output");
    Bytes all = {(u8 *)r.out, strlen(r.out)};
    check(utf8_valid(&all), "long output", "a character was cut");
}

static void test_programs(void) {
    ProcResult r = proc_run(&g_arena, HELLO, 20000);
    check(r.code == 3, "program", "its exit code is lost");
    check_text(r.out, HELLO_OUT, "output of a program");
    check(proc_run(&g_arena, (const char *[]){"no-such-program", NULL}, 1000).code == -1, "program",
          "one that does not exist was run");
    // Here the program waits for another one, which must not go on holding the pipe.
    u64 start = now_ms();
    r = proc_run(&g_arena, LASTING, 400);
    check(r.code == -1 && now_ms() - start < 3000, "program that takes too long",
          str_fmt(&g_arena, "%d after %d ms", r.code, (int)(now_ms() - start)));
#ifndef _WIN32
    char *late = in_box("late");
    proc_run(&g_arena,
             (const char *[]){"sh", "-c", "(sleep 1; echo x > \"$0\") & sleep 5", late, NULL}, 200);
    start = now_ms();
    r = proc_run(&g_arena, (const char *[]){"sh", "-c", "exec >&-; exec sleep 5", NULL}, 400);
    check(r.code == -1 && now_ms() - start < 3000, "program that closes its output",
          "it was waited for beyond the limit");
    sleep_ms(900);
    check(!path_exists(late), "program that takes too long", "what it had started went on");
#endif
}

#ifndef _WIN32
static void test_run_command(void) {
    check_text(run_command(&g_arena, (const char *[]){"printf", "\n  a b \n\n", NULL}), "a b",
               "command output");
    check(!run_command(&g_arena, (const char *[]){"false", NULL}), "failing command",
          "gave a result");
    check(!run_command(&g_arena, (const char *[]){"no-such-program-here", NULL}), "missing command",
          "gave a result");
}

// A program that closes its output and stays must not hold us longer than one that keeps it open.
static void test_time_limit(void) {
    u64 start = now_ms();
    ProcResult r = proc_run(&g_arena, (const char *[]){"sh", "-c", "exec >&-; exec sleep 10", NULL},
                            200);
    check(r.code == -1 && now_ms() - start < 5000, "time limit", "a silent program was waited for");
}
#endif

// ---- threads and time

typedef struct {
    Mutex mutex;
    Cond done;
    int count;
} Shared;

static void count_up(void *arg) {
    Shared *shared = arg;
    for (int i = 0; i < 10000; i++) {
        mutex_lock(&shared->mutex);
        shared->count++;
        mutex_unlock(&shared->mutex);
    }
    cond_signal(&shared->done);
}

static void test_threads(void) {
    Shared shared = {.mutex = MUTEX_INIT, .done = COND_INIT};
    Thread first, second;
    check(thread_start(&first, count_up, &shared) && thread_start(&second, count_up, &shared),
          "threads", "not started");
    mutex_lock(&shared.mutex);
    while (shared.count < 20000)
        cond_wait(&shared.done, &shared.mutex, 1000);
    mutex_unlock(&shared.mutex);
    thread_join(first);
    thread_join(second);
    check_number(shared.count, 20000, "counted by two threads");

    u64 start = now_ms();
    mutex_lock(&shared.mutex);
    // It may wake early, so it is asked again.
    while (now_ms() - start < 50)
        cond_wait(&shared.done, &shared.mutex, 60);
    mutex_unlock(&shared.mutex);
    check(now_ms() - start < 2000, "waiting with a limit", "took too long");
    start = now_us();
    sleep_ms(20);
    check(now_us() - start >= 19000, "sleep", "ended early");
}

int main(int argc, char **argv) {
    const char *const *arguments = program_arguments(&g_arena, &argc, argv);
    if (argc > 1) return print_arguments(arguments, argc);
    if (!make_box()) {
        err_fmt("FAILED: no temporary folder\n");
        return 1;
    }
    test_arena();
    test_errors();
    test_text();
    test_growing_text();
    test_lists();
    test_utf8();
    test_copy_text();
    test_parse_number();
    test_parse_bool();
    test_read_double();
    test_json_errors();
    test_json_tree();
    test_json_strings();
    test_json_numbers();
    test_fields();
    test_sha256();
    test_config_dir();
    test_json_files();
    test_replacing_files();
    test_long_path();
    test_make_dirs();
    test_arguments_and_output();
    test_programs();
#ifndef _WIN32
    test_run_command();
    test_time_limit();
#endif
    test_threads();
    remove_tree(g_box);
    arena_release(&g_arena);
    return g_failed != 0;
}
