// The ground everything stands on: memory, text, numbers, JSON, files, processes, threads.
#include "check.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/config.h"
#include "base/console.h"
#include "base/environment.h"
#include "base/fields.h"
#include "base/file.h"
#include "base/keys.h"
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

static Arena g_arena;
// Everything these tests write is in this folder.
static char *g_box;

// ---- memory

static void test_arena(void) {
    Arena a = {0};
    char *kept = str_dup(&a, "kept");
    ArenaMark mark = arena_mark(&a);
    for (size_t size = 1; size < 300000; size = size * 3 + 1) {
        u8 *piece = arena_alloc(&a, size);
        CHECK((uintptr_t)piece % 16 == 0);
        CHECK(piece[0] == 0 && piece[size - 1] == 0);
        memset(piece, 0xFF, size);
    }
    arena_rewind(&a, mark);
    const u8 *again = arena_alloc(&a, 1000);
    CHECK(!again[0] && !again[999]);
    CHECK_TEXT(kept, "kept");
    arena_reset(&a);
    CHECK(a.head != NULL);
    arena_release(&a);
    CHECK(a.head == NULL);
}

// ---- errors

static void test_errors(void) {
    Err err;
    CHECK(!fail(NULL, "nobody asks"));
    fail(&err, "%s", "first");
    fail(&err, "%s, then %d", err.msg, 2);
    CHECK_TEXT(err.msg, "first, then 2");
    fail_context(&err, "file %s", "x");
    CHECK_TEXT(err.msg, "file x: first, then 2");
    fail_system(&err, "x", 2);
    CHECK_CASE(str_starts(err.msg, "x: ") && str_ends(err.msg, " (os error 2)"), err.msg);
    fail_system(&err, NULL, 2);
    CHECK_CASE(!str_starts(err.msg, ":") && str_ends(err.msg, " (os error 2)"), err.msg);
#ifndef _WIN32
    CHECK_TEXT(err.msg, "No such file or directory (os error 2)");
#endif
}

// ---- text

static void test_text(void) {
    Arena *a = &g_arena;
    CHECK_TEXT(str_trim(a, " \t a b\r\n"), "a b");
    CHECK_TEXT(str_trim(a, "  "), "");
    CHECK_TEXT(str_lower(a, "ABC É z"), "abc É z");
    CHECK_TEXT(str_replace(a, "a-b--c", "-", "+-"), "a+-b+-+-c");
    CHECK_TEXT(str_replace(a, "abc", "", "x"), "abc");
    CHECK(str_dup(a, NULL) == NULL && str_eq(NULL, NULL) && !str_eq("", NULL));
    CHECK(str_eqi("Ab", "aB") && !str_eqi("ab", "abc") && !str_eqi(NULL, ""));
    CHECK(str_cmpi("a", "B") < 0 && str_cmpi("b", "A") > 0 && !str_cmpi("x", "X"));
    CHECK(str_starts("abc", "ab") && !str_starts("a", "ab") && str_startsi("ABc", "ab"));
    CHECK(str_ends("abc", "bc") && !str_ends("c", "bc") && str_endsi("aBC", "bc"));
    CHECK_TEXT(str_findi("one TWO two", "two"), "TWO two");
    CHECK(!str_findi("abc", "") && !str_findi("abc", "d"));
    CHECK(str_is(" On\n", "on") && !str_is("one", "on") && !str_is("", "on"));
    CHECK(is_blank(NULL) && is_blank(" \n") && !is_blank(" x"));
    CHECK(hex_digit('9') == 9 && hex_digit('f') == 15 && hex_digit('A') == 10 && hex_digit('g') < 0
          && hex_digit('/') < 0 && hex_digit('`') < 0);
}

static void test_growing_text(void) {
    Buf b = {.arena = &g_arena};
    CHECK_TEXT(buf_str(&b), "");
    char wide[301];
    memset(wide, 'w', 300);
    wide[300] = 0;
    for (int i = 0; i < 50; i++) {
        buf_fmt(&b, "%d", i % 10);
        buf_fmt(&b, "%s", wide);
        buf_putc(&b, ',');
    }
    CHECK(b.len == 50 * 302);
    CHECK(strlen(buf_str(&b)) == 50 * 302);
    b.len = 0;
    CHECK_TEXT(buf_str(&b), "");
}

static void test_lists(void) {
    StrList l = str_split(&g_arena, "c,,a,b", ',');
    CHECK(l.len == 4);
    list_sort(&l);
    CHECK_TEXT(list_join(&g_arena, &l, "|"), "|a|b|c");
    CHECK(list_has(&l, "b") && !list_has(&l, "d"));
    CHECK(str_split(&g_arena, "", ',').len == 1);
    StrList many = {.arena = &g_arena};
    for (int i = 0; i < 100; i++)
        list_push(&many, str_fmt(&g_arena, "%d", i));
    CHECK(many.len == 100 && str_eq(many.at[0], "0") && str_eq(many.at[99], "99"));
}

// Every character there is, and that nothing else is taken for one.
static void test_utf8(void) {
    for (u32 character = 1; character < 0x110000; character++) {
        if (character >= 0xD800 && character < 0xE000) continue;
        char text[5] = {0};
        int len = utf8_put(text, character);
        const char *at = text;
        if (utf8_next(&at) == character && at == text + len) continue;
        CHECK_CASE(false, str_fmt(&g_arena, "U+%04X", character));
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
        CHECK(!utf8_valid(&bytes));
        CHECK_TEXT(utf8_clean(&g_arena, bytes.ptr, bytes.len), bad[i].clean);
    }
    Bytes good = {(u8 *)"é\uFFFD€", 8}, with_nul = {(u8 *)"a\0b", 3};
    CHECK(utf8_valid(&good) && !utf8_valid(&with_nul));
    CHECK(utf8_len("aé€😀") == 4);
}

static void test_copy_text(void) {
    static const char *const cuts[] = {"", "", "é", "é", "é", "é€", "é€"};
    for (size_t cap = 1; cap <= COUNT(cuts); cap++) {
        char text[8];
        copy_text(text, cap, "é€😀");
        CHECK_TEXT(text, cuts[cap - 1]);
    }
    char text[4];
    copy_text(text, sizeof text, "\x80\x80\x80\x80\x80");
    CHECK(strlen(text) == 3);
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
        CHECK_CASE(parse_number(numbers[i].text, &value) == numbers[i].ok, numbers[i].text);
        CHECK_CASE(value == numbers[i].value, numbers[i].text);
    }
}

static void test_parse_bool(void) {
    bool value = false;
    CHECK(parse_bool(" ON ", &value) && value);
    CHECK(parse_bool("No", &value) && !value);
    CHECK(!parse_bool("", &value) && !parse_bool("2", &value) && !parse_bool("onn", &value));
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
        CHECK_CASE(end == wanted_end && (memcmp(&got, &wanted, sizeof got) == 0 || got != got),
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
        CHECK_CASE(!json_parse(&g_arena, bad[i].text, &err), bad[i].text);
        CHECK_TEXT_CASE(err.msg, bad[i].problem, bad[i].text);
    }
    char deep[129] = {0};
    memset(deep, '[', 128);
    CHECK(!json_parse(&g_arena, deep, &err));
    CHECK_TEXT(err.msg, "recursion limit exceeded at line 1 column 128");
}

static void test_json_tree(void) {
    static const char TEXT[] =
        "{\"b\":[1,-2.5,1e300,true,null,\"\\\"\\\\\\n\\u0001é\"],\"a\":{},\"c\":[]}";
    Json *j = json_parse(&g_arena, TEXT, NULL);
    CHECK_TEXT(json_text(&g_arena, j, false), str_replace(&g_arena, TEXT, "1e300", "1e+300"));
    Json *copy = json_parse(&g_arena, TEXT, NULL);
    json_sort(copy);
    json_set(copy, "a", json_new_int(&g_arena, 1));
    json_set(copy, "c", json_new_str(&g_arena, NULL));
    json_set(copy, "d", json_new_bool(&g_arena, false));
    json_set(copy, "b", json_new_double(&g_arena, 3));
    CHECK_TEXT(json_text(&g_arena, copy, false), "{\"a\":1,\"b\":3.0,\"c\":null,\"d\":false}");
    CHECK(copy->count == 4);
    CHECK(json_get(json_get(NULL, "x"), "y") == NULL && json_int(NULL, 5) == 5);
    CHECK(json_double(json_get(copy, "a"), 0) == 1 && json_int(json_get(copy, "b"), 9) == 9);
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
        CHECK_TEXT_CASE(json_str(json_parse(&g_arena, strings[i].json, NULL), NULL),
                        strings[i].text, strings[i].json);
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
        CHECK_TEXT(json_text(&g_arena, json_new_double(&g_arena, printed[i].number), false),
                   printed[i].text);
    const Json *big = json_parse(&g_arena, "9223372036854775808", NULL);
    CHECK(json_is(big, JSON_DOUBLE));
    CHECK(json_int(json_parse(&g_arena, "-9223372036854775808", NULL), 0) == INT64_MIN);
}

static void test_fields(void) {
    static const char *const WORDS[] = {"off", "on"};
    const Json *j = json_parse(&g_arena,
                               "{\"yes\":true,\"n\":7,\"s\":\"on\",\"l\":[1],\"none\":null}", NULL);
    Fields f = fields_of(j);
    CHECK(field_bool(&f, "yes") && field_int(&f, "n", 0, 7) == 7 && str_eq(field_str(&f, "s"), "on")
          && field_choice(&f, "s", WORDS, 2) == 1 && field_list(&f, "l")->count == 1);
    CHECK(field_bool_or(&f, "x", true) && field_int_or(&f, "x", 0, 9, 5) == 5
          && !field_list_or_none(&f, "x") && !field_optional_str(&f, "none")
          && field_optional_u16(&f, "x") == -1 && field_optional_u16(&f, "n") == 7);
    CHECK(f.ok);
    field_int(&f, "n", 0, 6);
    CHECK(!f.ok);
    f = fields_of(j);
    field_bool_or(&f, "n", false);
    CHECK(!f.ok);
    f = fields_of(j);
    field_choice(&f, "s", WORDS, 1);
    CHECK(!f.ok);
    CHECK(!fields_of(field_list(&f, "l")).ok);
}

// ---- keys

static void test_key_names(void) {
    for (int key = KEY_ENTER; key <= KEY_F12; key++)
        CHECK(key_name(key) && (int)key_by_name(key_name(key)) == key);
    for (int key = '0'; key <= 'Z'; key++) {
        const char *name = key_name(key);
        CHECK(!name == (key > '9' && key < 'A'));
        CHECK(!name || (int)key_by_name(name) == key);
    }
    static const struct {
        const char *name;
        KeyCode key;
    } KEYS[] = {
        {" k ", 'K'},           {"ARROWUP", KEY_UP},
        {"prior", KEY_PAGE_UP}, {"Next", KEY_PAGE_DOWN},
        {"space", KEY_SPACE},   {"return", KEY_ENTER},
        {"f12", KEY_F12},       {"Back\n", KEY_BACKSPACE},
        {"F13", KEY_NONE},      {"", KEY_NONE},
        {" ", KEY_NONE},        {"-", KEY_NONE},
        {"kk", KEY_NONE},       {"up down", KEY_NONE},
        {"é", KEY_NONE},
    };
    for (size_t i = 0; i < COUNT(KEYS); i++)
        CHECK_CASE(key_by_name(KEYS[i].name) == KEYS[i].key, KEYS[i].name);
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
        CHECK_TEXT(hash, known[i].hash);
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
        CHECK_TEXT(hash, other);
    }
}

// ---- files and folders

static char *in_box(const char *name) {
    return path_join(&g_arena, g_box, name);
}

#ifdef _WIN32
static const char *const CONFIG_BASE = "APPDATA", *const CONFIG_HOME = "USERPROFILE";
#else
static const char *const CONFIG_BASE = "XDG_CONFIG_HOME", *const CONFIG_HOME = "HOME";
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
    CHECK_TEXT(config_dir(&g_arena), path_join(&g_arena, in_box("config é"), "asusdisplay"));
    CHECK(path_is_dir(config_dir(&g_arena)));
    set_variable(CONFIG_BASE, "");
    set_variable(CONFIG_HOME, in_box("home"));
    CHECK_TEXT(config_dir(&g_arena),
               path_join(&g_arena, path_join(&g_arena, in_box("home"), ".config"), "asusdisplay"));
    CHECK(path_is_dir(config_dir(&g_arena)));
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
        CHECK_CASE((load_json(&g_arena, "file.json") != NULL) == files[i].ok, files[i].text);
    }
    CHECK(!load_json(&g_arena, "none.json"));

    Json *j = json_parse(&g_arena, "{\"b\":[1,2.5,\"é\"],\"a\":{}}", NULL);
    CHECK_CASE(save_json("saved.json", j, &err), err.msg);
    CHECK_TEXT(read_text(&g_arena, config_path(&g_arena, "saved.json")),
               "{\n  \"b\": [\n    1,\n    2.5,\n    \"é\"\n  ],\n  \"a\": {}\n}");
    CHECK_TEXT(json_text(&g_arena, load_json(&g_arena, "saved.json"), false),
               "{\"b\":[1,2.5,\"é\"],\"a\":{}}");
    CHECK_CASE(write_json(in_box("new/folder/file.json"), j, &err), err.msg);
    CHECK(!write_json(path_join(&g_arena, config_path(&g_arena, "saved.json"), "x.json"), j, &err));
    CHECK_CASE(str_starts(err.msg, config_path(&g_arena, "saved.json")), err.msg);
}

// The settings people have must survive whatever happens while they are written: the old file stays
// until the new one is complete.
static void test_replacing_files(void) {
    const char *path = in_box("replaced.json");
    Json *before = json_parse(&g_arena, "{\"a\":1}", NULL),
         *after = json_parse(&g_arena, "{\"a\":2}", NULL);
    Err err = {0};
    CHECK_CASE(write_json(path, before, &err) && write_json(path, after, &err), err.msg);
    CHECK_TEXT(read_text(&g_arena, path), "{\n  \"a\": 2\n}");
#ifndef _WIN32
    const char *link_path = in_box("link.json");
    struct stat old_file, new_file;
    chmod(path, 0600);
    CHECK(stat(path, &old_file) == 0 && symlink(path, link_path) == 0);
    CHECK_CASE(write_json(link_path, before, &err), err.msg);
    CHECK(lstat(link_path, &new_file) == 0 && S_ISLNK(new_file.st_mode));
    CHECK_TEXT(read_text(&g_arena, path), "{\n  \"a\": 1\n}");
    CHECK(stat(path, &new_file) == 0 && new_file.st_ino != old_file.st_ino);
    CHECK((new_file.st_mode & 0777) == 0600);
    char longest[251] = {0};
    memset(longest, 'x', sizeof longest - 1);
    for (int i = 0; i < 2; i++)
        CHECK_CASE(write_json(in_box(longest), after, &err), err.msg);
    CHECK_CASE(write_json("/dev/null", after, &err) && !path_is_file("/dev/null"), err.msg);
#endif
    StrList names = list_dir(&g_arena, g_box);
    for (size_t i = 0; i < names.len; i++)
        CHECK_CASE(!str_ends(names.at[i], ".tmp"), names.at[i]);
}

// Windows takes a path of more than 260 characters only in a form of its own.
static void test_long_path(void) {
    enum { NAME = 120 };
    char name[NAME + 1];
    memset(name, 'n', NAME);
    name[NAME] = 0;
    char *folder = path_join(&g_arena, g_box, name);
    char *deep = path_join(&g_arena, folder, str_fmt(&g_arena, "%s%s", name, name + NAME / 2));
    Err err = {0};
    CHECK_CASE(make_dirs(folder, &err) && write_atomic(deep, "one", 3, false, &err), err.msg);
    CHECK_TEXT(read_text(&g_arena, deep), "one");
    CHECK(path_is_file(deep) && remove_file(deep) && !path_exists(deep));

    char *inner = path_join(&g_arena, path_join(&g_arena, folder, name), name);
    CHECK_CASE(make_dirs(inner, &err) && make_dirs(inner, &err) && path_is_dir(inner), err.msg);
    CHECK_CASE(write_text(path_join(&g_arena, inner, "file"), "two", &err), err.msg);
    StrList names = list_dir(&g_arena, inner);
    CHECK(names.len == 1 && str_eq(names.at[0], "file"));
}

static void test_make_dirs(void) {
    Err err = {0};
    CHECK_CASE(make_dirs(in_box("a/b/c/"), &err) && path_is_dir(in_box("a/b/c")), err.msg);
    CHECK_CASE(write_text(in_box("file"), "", &err), err.msg);
    CHECK(!make_dirs(in_box("file"), NULL) && !make_dirs(in_box("file/a/b"), &err));
    CHECK_CASE(str_starts(err.msg, in_box("file/a/b: ")), err.msg);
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
    CHECK(r.code == 0);
    CHECK_TEXT(str_dupn(&g_arena, r.out, MIN(strlen(r.out), strlen(WANT))), WANT);
    CHECK(strlen(r.out) == strlen(WANT) + 3 * MANY);
    Bytes all = {(u8 *)r.out, strlen(r.out)};
    CHECK(utf8_valid(&all));
}

static void test_programs(void) {
    ProcResult r = proc_run(&g_arena, HELLO, 20000);
    CHECK(r.code == 3);
    CHECK_TEXT(r.out, HELLO_OUT);
    CHECK(proc_run(&g_arena, (const char *[]){"no-such-program", NULL}, 1000).code == -1);
    // Here the program waits for another one, which must not go on holding the pipe.
    u64 start = now_ms();
    r = proc_run(&g_arena, LASTING, 400);
    CHECK_CASE(r.code == -1 && now_ms() - start < 3000,
               str_fmt(&g_arena, "%d after %d ms", r.code, (int)(now_ms() - start)));
#ifndef _WIN32
    char *late = in_box("late");
    proc_run(&g_arena,
             (const char *[]){"sh", "-c", "(sleep 1; echo x > \"$0\") & sleep 5", late, NULL}, 200);
    start = now_ms();
    r = proc_run(&g_arena, (const char *[]){"sh", "-c", "exec >&-; exec sleep 5", NULL}, 400);
    CHECK(r.code == -1 && now_ms() - start < 3000);
    sleep_ms(900);
    CHECK(!path_exists(late));
#endif
}

#ifndef _WIN32
static void test_run_command(void) {
    CHECK_TEXT(run_command(&g_arena, (const char *[]){"printf", "\n  a b \n\n", NULL}), "a b");
    CHECK(!run_command(&g_arena, (const char *[]){"false", NULL}));
    CHECK(!run_command(&g_arena, (const char *[]){"no-such-program-here", NULL}));
}

// A program that closes its output and stays must not hold us longer than one that keeps it open.
static void test_time_limit(void) {
    u64 start = now_ms();
    ProcResult r = proc_run(&g_arena, (const char *[]){"sh", "-c", "exec >&-; exec sleep 10", NULL},
                            200);
    CHECK(r.code == -1 && now_ms() - start < 5000);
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
    CHECK(thread_start(&first, count_up, &shared) && thread_start(&second, count_up, &shared));
    mutex_lock(&shared.mutex);
    while (shared.count < 20000)
        cond_wait(&shared.done, &shared.mutex, 1000);
    mutex_unlock(&shared.mutex);
    thread_join(first);
    thread_join(second);
    CHECK(shared.count == 20000);

    u64 start = now_ms();
    mutex_lock(&shared.mutex);
    // It may wake early, so it is asked again.
    while (now_ms() - start < 50)
        cond_wait(&shared.done, &shared.mutex, 60);
    mutex_unlock(&shared.mutex);
    CHECK(now_ms() - start < 2000);
    start = now_us();
    sleep_ms(20);
    CHECK(now_us() - start >= 19000);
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
    test_key_names();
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
    remove_folder(&g_arena, g_box);
    arena_release(&g_arena);
    return failures != 0;
}
