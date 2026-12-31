// Profiles: the text of the files, compared with what version 1.2 wrote, and the folder they are
// in.
#include "check.h"
#include "monitor/codes.h"
#include "base/config.h"
#include "saved/profiles.h"

static void test_file_names(Arena *a) {
    static const char *const NAMES[][2] = {
        {"Night", "Night"},   {" a/b:c ", "a_b_c"}, {"", "profile"},  {"___", "profile"},
        {"é", "profile"},     {"xéy", "x_y"},       {"con", "_con"},  {"Aux ", "_Aux"},
        {"COM1", "_COM1"},    {"lpt9", "_lpt9"},    {"COM0", "COM0"}, {"COM10", "COM10"},
        {"../../etc", "etc"},
    };
    for (size_t i = 0; i < COUNT(NAMES); i++)
        CHECK_TEXT(profile_file_name(a, NAMES[i][0]), NAMES[i][1]);
}

// The basic values of a monitor are in the file twice. On a ProArt the picture mode is another
// code.
static void test_making_one(Arena *a) {
    Snapshot values = {0};
    static const u8 CODES[] = {VCP_BRIGHTNESS, VCP_VOLUME, VCP_PROART_PRESET, VCP_OSD_SHORTCUTS};
    for (size_t i = 0; i < COUNT(CODES); i++)
        snapshot_put(&values, CODES[i], 7);
    snapshot_put(&values, VCP_SWITCHES, 30793);

    Model proart = model_from_name("PA32UCXR"), gaming = model_from_name("ROG PG27AQDM");
    Profile p = profile_from("Mine", &proart, &values);
    CHECK_TEXT(
        json_text(a, profile_json(a, &p), false),
        "{\"name\":\"Mine\",\"model\":\"PA32UCXR\",\"vcp_values\":{\"0x10\":7,\"0x62\":7,\"0xE3\":7,"
        "\"0xFB\":7,\"0xFD\":30793},\"asus_compat\":{\"0x10\":7,\"0xE3\":7}}");
    snapshot_put(&values, VCP_MODE, 4);
    p = profile_from("Mine", &gaming, &values);
    CHECK(codes_count(&p.asus.has) == 2 && codes_have(&p.asus.has, VCP_MODE)
          && p.asus.value[VCP_MODE] == 4);

    Profile copy = profile_copy(a, &p);
    CHECK(copy.name != p.name && str_eq(copy.name, p.name) && copy.model != p.model
          && str_eq(copy.model, p.model));
    CHECK_TEXT(json_text(a, profile_json(a, &copy), false),
               json_text(a, profile_json(a, &p), false));
}

// ---- reading

static const char *parse_and_print(Arena *a, const char *json) {
    Profile p;
    Err err;
    if (!profile_parse(a, json, "Fallback", &p, &err)) return str_dup(a, err.msg);
    return json_text(a, profile_json(a, &p), false);
}

static void test_own_format(Arena *a) {
    CHECK_TEXT(
        parse_and_print(
            a, "{\"name\":\"N\",\"model\":\"M\",\"vcp_values\":{\"0x12\":1,\"0x10\":65535}}"),
        "{\"name\":\"N\",\"model\":\"M\",\"vcp_values\":{\"0x10\":65535,\"0x12\":1},\"asus_compat\":{}}");
    // A blank name is replaced, and an empty profile refused.
    CHECK_TEXT(
        parse_and_print(
            a,
            "{\"name\":\" \",\"model\":\"M\",\"vcp_values\":{\"0x10\":1},\"asus_compat\":{\"0x10\":5}}"),
        "{\"name\":\"Fallback\",\"model\":\"M\",\"vcp_values\":{\"0x10\":1},\"asus_compat\":{\"0x10\":5}}");
    CHECK_TEXT(parse_and_print(a, "{\"name\":\"N\",\"model\":\"M\",\"vcp_values\":{}}"),
               "no VCP values found in profile JSON");
    // Codes in other spellings. Of two for the same code the last in the order of the keys counts.
    CHECK_TEXT(
        parse_and_print(
            a,
            "{\"name\":\"N\",\"model\":\"M\",\"vcp_values\":{\"10\":2,\"0X10\":3,\"0x10\":4,\" e3 \":5,\"x\":6}}"),
        "{\"name\":\"N\",\"model\":\"M\",\"vcp_values\":{\"0x10\":2,\"0xE3\":5},\"asus_compat\":{}}");
}

static void test_displaywidget_format(Arena *a) {
    // Values that do not fit 16 bits are left out, and so is what is no number.
    CHECK_TEXT(
        parse_and_print(
            a,
            "{\"ModelName\":\"PA32UCXR\",\"ProductLine\":\"ProArt\",\"DisplayMode\":\"s/RGB\","
            "\"vcp\":{\"E3\":\"1535\",\"10\":\"40\",\"E6\":\"0x2\",\"1a\":48,\"16\":70000,\"18\":true}}"),
        "{\"name\":\"s_RGB\",\"model\":\"PA32UCXR\",\"vcp_values\":{\"0x10\":40,\"0x1A\":48,\"0xE3\":1535,\"0xE6\":2},"
        "\"asus_compat\":{\"0x10\":40,\"0x1A\":48,\"0xE3\":1535,\"0xE6\":2}}");
    // Only the codes, with nothing around them.
    CHECK_TEXT(parse_and_print(a, "{\"0x10\":\"30\",\"12\":5}"),
               "{\"name\":\"Fallback\",\"model\":\"ASUS\",\"vcp_values\":{\"0x10\":30,\"0x12\":5},"
               "\"asus_compat\":{\"0x10\":30,\"0x12\":5}}");
    CHECK_TEXT(parse_and_print(a, "{\"+10\":50,\"-12\":60,\"0x+1\":1,\"100\":1,\"\":1,\"ZZ\":1}"),
               "no VCP values found in profile JSON");
}

static void test_damaged_text(Arena *a) {
    static const char *const BROKEN[] = {"", "{", "[]", "5", "{\"10\":1}x", "{\"10\":1,}"};
    for (size_t i = 0; i < COUNT(BROKEN); i++)
        CHECK(str_starts(parse_and_print(a, BROKEN[i]), "invalid profile JSON"));
}

// ---- the folder

static Profile brightness_only(const char *name, u16 brightness) {
    Profile p = {.name = name, .model = "X"};
    snapshot_put(&p.values, VCP_BRIGHTNESS, brightness);
    return p;
}

static void test_folder(Arena *a) {
    const char *dir = profiles_dir(a);
    Profile slash = brightness_only("A/B", 50), renamed = brightness_only("Renamed", 60), found;
    const char *path = profile_save(a, &slash, NULL);
    CHECK_TEXT(path, path_join(a, dir, "A_B.json"));
    CHECK_TEXT(
        read_text(a, path),
        "{\n  \"name\": \"A/B\",\n  \"model\": \"X\",\n  \"vcp_values\": {\n    \"0x10\": 50\n  },\n  \"asus_compat\": {}\n}");
    Err err;
    CHECK(profile_load(a, "a/b", &found, &err) && str_eq(found.name, "A/B")
          && found.values.value[VCP_BRIGHTNESS] == 50);
    // The same file name, but not the same profile.
    CHECK(!profile_load(a, "A:B", &found, &err));
    CHECK_TEXT(err.msg, "profile 'A:B' not found");

    // A profile counts under the name inside the file, whatever the file is called.
    const char *elsewhere = path_join(a, dir, "something else.json");
    CHECK(profile_export(&renamed, elsewhere, NULL) && profile_load(a, "RENAMED", &found, NULL));
    CHECK(write_text(path_join(a, dir, "broken.json"), "{", NULL)
          && write_text(path_join(a, dir, "no model.json"),
                        "{\"name\":\"N\",\"vcp_values\":{\"0x10\":1}}", NULL)
          && write_text(path_join(a, dir, "notes.txt"), "{}", NULL));
    Profiles all = profiles_list(a);
    CHECK(all.count == 2 && str_eq(all.at[0].name, "A/B") && str_eq(all.at[1].name, "Renamed"));
    CHECK(profile_delete("renamed", NULL) && !path_exists(elsewhere) && path_exists(path));
    CHECK(!profile_delete("renamed", &err));
}

// Names that come to the same file name are still different profiles.
static void test_names_alike(Arena *a) {
    static const char *const NAMES[] = {"Ночь", "День", "夜", "Cafe/1", "Cafe_1"};
    static const char *const FILES[] = {"profile.json", "profile-2.json", "profile-3.json",
                                        "Cafe_1.json", "Cafe_1-2.json"};
    const char *dir = profiles_dir(a);
    Profile found;
    // The second time each one replaces itself.
    for (u16 round = 0; round < 2; round++) {
        for (u16 i = 0; i < COUNT(NAMES); i++) {
            Profile p = brightness_only(NAMES[i], (u16)(round * 10 + i));
            CHECK_TEXT(profile_save(a, &p, NULL), path_join(a, dir, FILES[i]));
        }
    }
    for (u16 i = 0; i < COUNT(NAMES); i++)
        CHECK(profile_load(a, NAMES[i], &found, NULL)
              && found.values.value[VCP_BRIGHTNESS] == 10 + i);
    // A file the user has renamed stays the only one of its profile.
    const char *renamed = path_join(a, dir, "mine.json");
    CHECK(remove_file(path_join(a, dir, FILES[0])));
    Profile night = brightness_only(NAMES[0], 1);
    CHECK(profile_export(&night, renamed, NULL));
    CHECK_TEXT(profile_save(a, &night, NULL), renamed);
    for (size_t i = 0; i < COUNT(NAMES); i++)
        CHECK(profile_delete(NAMES[i], NULL));
}

// ---- files of the user's choice

static void test_export(Arena *a) {
    Profile p = brightness_only("A/B", 50);
    const char *path = path_join(a, config_dir(a), "for asus.json");
    CHECK(profile_export_displaywidget(&p, LINE_PROART, path, NULL));
    CHECK_TEXT(read_text(a, path),
               "{\n  \"ModelName\": \"X\",\n  \"ProductLine\": \"ProArt\",\n"
               "  \"DisplayMode\": \"A/B\",\n  \"vcp\": {\n    \"10\": \"50\"\n  }\n}");
}

static void test_import(Arena *a) {
    // The profile gets the name of the file when there is none inside, and a copy is kept with the
    // others.
    const char *plain = path_join(a, config_dir(a), "My profile!.json");
    const char *kept = path_join(a, profiles_dir(a), "My profile.json");
    Profile found;
    Err err;
    CHECK(write_text(plain, "{\"10\":\"44\"}", NULL) && profile_import(a, plain, &found, &err)
          && str_eq(found.name, "My profile"));
    CHECK_TEXT(read_text(a, kept),
               "{\n  \"name\": \"My profile\",\n  \"model\": \"ASUS\",\n  \"vcp_values\": {\n"
               "    \"0x10\": 44\n  },\n  \"asus_compat\": {\n    \"0x10\": 44\n  }\n}");

    const char *missing = path_join(a, config_dir(a), "missing.json");
    CHECK(!profile_import(a, missing, &found, &err) && str_starts(err.msg, missing));
    CHECK(write_text(plain, str_fmt(a, "{\"10\":\"44\"%300000s}", ""), NULL)
          && !profile_import(a, plain, &found, &err));
    CHECK(str_ends(err.msg, "too large for a profile"));
    CHECK(write_text(plain, "{\"10\":\"44\",\"DisplayMode\":\"\xFF\"}", NULL)
          && !profile_import(a, plain, &found, &err));
    CHECK(str_ends(err.msg, "stream did not contain valid UTF-8"));
}

int main(void) {
    Arena a = {0};
    const char *home = use_private_home(&a);
    test_file_names(&a);
    test_making_one(&a);
    test_own_format(&a);
    test_displaywidget_format(&a);
    test_damaged_text(&a);
    test_folder(&a);
    test_names_alike(&a);
    test_export(&a);
    test_import(&a);
    remove_folder(&a, home);
    arena_release(&a);
    return failures != 0;
}
