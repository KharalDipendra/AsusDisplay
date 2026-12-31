// What the command-line tool can ask, on two simulated monitors: the answers, what they look like
// on the connection, and what comes back from an app of another version.
#include "check.h"
#include "monitor/codes.h"
#include "cli/answer.h"
#include "remote/query.h"
#include "remote/report.h"
#include "saved/profiles.h"
#include <string.h>

static Arena g_arena;
// For a loop over cases: says which one.
#define CHECK_CASE(ok, name) check(__FILE__, __LINE__, ok, name)

// ---- simulated monitors

struct Ddc {
    const char *caps;
    Vcp values[256];
    CodeSet has;
    int reads;
    // Takes no more writes.
    bool is_stuck;
};

bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err) {
    d->reads++;
    *out = d->values[code];
    return codes_have(&d->has, code) || fail(err, "no answer to 0x%02X", code);
}
bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    if (d->is_stuck) return fail(err, "no answer to 0x%02X", code);
    d->values[code].current = value;
    return true;
}
char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    (void)err;
    return str_dup(a, d->caps);
}
bool ddc_is_silent(const Ddc *d) {
    (void)d;
    return false;
}
void ddc_set_sleep_multiplier(Ddc *d, double multiplier) {
    (void)d, (void)multiplier;
}
void ddc_close(Ddc *d) {
    (void)d;
}
// finder.c wants it, but the monitors here are opened one by one.
Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    (void)a;
    (void)options;
    *count = 0;
    return NULL;
}

static void has_code(Ddc *d, u8 code, u16 current, u16 max) {
    codes_add(&d->has, code);
    d->values[code] = (Vcp){current, max};
}

// An OLED gaming monitor, and one of another maker that has little.
static Ddc g_wires[2];
static Monitor g_monitors[2];

static void plug_in(void) {
    g_wires[0] = (Ddc){.caps = "(prot(monitor)vcp(10 12 60(0F 11) DC(01 02 05) E3 FD FF))"};
    has_code(&g_wires[0], VCP_VERSION, 0x0056, 0x0204);
    has_code(&g_wires[0], VCP_BRIGHTNESS, 40, 100);
    has_code(&g_wires[0], 0x60, 0x0F, 0x11);
    has_code(&g_wires[0], 0xDC, 5, 5);
    has_code(&g_wires[0], VCP_FIRMWARE, 0, 105);
    g_wires[1] = (Ddc){.caps = "(prot(monitor)vcp(10 12))"};
    has_code(&g_wires[1], VCP_BRIGHTNESS, 7, 100);
    has_code(&g_wires[1], 0x12, 70, 100);

    Edid edid = {.manufacturer = "AUS", .has_serial = true, .serial = "S1"};
    Display first = {.ddc = &g_wires[0], .id = "bus5", .connector = "DP-1", .has_edid = true};
    first.edid = edid;
    first.edid.has_name = true;
    copy_text(first.edid.name, sizeof first.edid.name, "PG27AQDM");
    monitor_open(&g_monitors[0], &first);
    monitor_open(&g_monitors[1], &(Display){.ddc = &g_wires[1], .id = "bus6"});
    for (size_t i = 0; i < COUNT(g_monitors); i++)
        g_monitors[i].no_pauses = true;
}
static void unplug(void) {
    for (size_t i = 0; i < COUNT(g_monitors); i++)
        monitor_close(&g_monitors[i]);
}

// ---- helpers

static bool run(const Query *query, Answer *out, Err *err) {
    return query_run(&g_arena, g_monitors, COUNT(g_monitors), query, out, err);
}
static const char *text_of(const Json *json) {
    return json_text(&g_arena, json, false);
}
static Json *parsed(const char *text) {
    return json_parse(&g_arena, text, NULL);
}

// Whoever reads it gets the same rows again.
#define CHECK_ROUND_TRIP(answer) check_round_trip(__LINE__, answer)
static void check_round_trip(int line, const Answer *answer) {
    const char *sent = text_of(answer_json(&g_arena, answer));
    Answer got;
    bool ok = answer_from_json(&g_arena, parsed(sent), answer->kind, &got, NULL) == REPLY_ANSWERS;
    check(__FILE__, line, ok && got.count == answer->count, "an answer that can be read");
    if (!ok) return;
    check_text(__FILE__, line, text_of(answer_json(&g_arena, &got)), sent);
    // What the tool prints is the same with and without the app.
    check_text(__FILE__, line, text_of(all_rows_json(&g_arena, &got)),
               text_of(all_rows_json(&g_arena, answer)));
}

// ---- running a query

static void test_list(void) {
    Answer answer;
    CHECK(run(&(Query){.kind = QUERY_MONITORS}, &answer, NULL) && answer.count == 2);
    CHECK(answer.monitors[1].index == 1 && !answer.monitors[1].serial);
    CHECK(answer.monitors[0].is_asus && answer.monitors[0].is_oled && !answer.change_count);
    CHECK_TEXT(text_of(answer_json(&g_arena, &answer)),
               "{\"ok\":true,\"monitors\":["
               "{\"index\":0,\"model\":\"PG27AQDM\",\"id\":\"bus5\",\"connector\":\"DP-1\","
               "\"manufacturer\":\"AUS\",\"serial\":\"S1\",\"product_line\":\"Gaming\","
               "\"is_asus\":true,\"is_oled\":true},"
               "{\"index\":1,\"model\":\"unknown\",\"id\":\"bus6\",\"product_line\":\"Unknown\","
               "\"is_asus\":false,\"is_oled\":false}]}");
    CHECK_ROUND_TRIP(&answer);
}

static void test_get(void) {
    Query query = {.kind = QUERY_GET, .get = {"Brightness"}};
    Answer answer;
    Err err;
    CHECK(run(&query, &answer, NULL) && answer.count == 1 && !answer.change_count);
    CHECK_TEXT(text_of(answer_json(&g_arena, &answer)),
               "{\"ok\":true,\"items\":[{\"model\":\"PG27AQDM\",\"id\":\"bus5\","
               "\"text\":\"40 / 100\",\"key\":\"brightness\",\"label\":\"Brightness\","
               "\"group\":\"Picture\",\"code\":\"0x10\",\"current\":40,\"max\":100,"
               "\"unavailable\":false}]}");
    CHECK_ROUND_TRIP(&answer);

    // It asks the monitor again, however soon.
    g_wires[0].values[VCP_BRIGHTNESS].current = 41;
    CHECK(run(&query, &answer, NULL) && answer.settings[0].current == 41);

    query.display = "all";
    CHECK(run(&query, &answer, NULL) && answer.count == 2);
    CHECK_TEXT(answer.settings[1].text, "7 / 100");

    query = (Query){.kind = QUERY_GET, .get = {"mode"}};
    CHECK(run(&query, &answer, NULL) && answer.settings[0].selected
          && !answer.settings[0].is_switch);
    CHECK_ROUND_TRIP(&answer);

    query.get.key = "nonsense";
    CHECK(!run(&query, &answer, &err) && !answer.count);
    CHECK_TEXT(err.msg, "unknown feature 'nonsense', see 'features --all'");
    query = (Query){.kind = QUERY_GET, .display = "9", .get = {"brightness"}};
    CHECK(!run(&query, &answer, &err) && !answer.count);
}

static const SettingRow *row_named(const StatusRow *status, const char *key) {
    for (size_t i = 0; i < status->count; i++)
        if (str_eq(status->settings[i].key, key)) return &status->settings[i];
    return NULL;
}

static void test_status(void) {
    Answer few, all;
    CHECK(run(&(Query){.kind = QUERY_STATUS}, &few, NULL) && few.count == 1);
    CHECK(run(&(Query){.kind = QUERY_STATUS, .status = {.all = true}}, &all, NULL));
    CHECK(few.statuses[0].count < all.statuses[0].count);

    // Contrast is in the capabilities, but the monitor does not answer.
    const SettingRow *contrast = row_named(&few.statuses[0], "contrast");
    CHECK(contrast && !contrast->was_read && !contrast->text);
    if (contrast) CHECK_TEXT(contrast->error, "no answer to 0x12");
    // Actions have no value to show.
    CHECK(!row_named(&all.statuses[0], "reset"));
    CHECK_ROUND_TRIP(&few);
    CHECK_ROUND_TRIP(&all);

    // Settings that share a code are read with one message.
    g_wires[0].reads = 0;
    CHECK(run(&(Query){.kind = QUERY_STATUS, .status = {.all = true}}, &all, NULL));
    CHECK(g_wires[0].reads > 0 && (size_t)g_wires[0].reads < all.statuses[0].count);
}

static void test_set(void) {
    Query query = {.kind = QUERY_SET, .display = "bus6", .set = {"brightness", "+5", false}};
    Answer answer;
    Err err;
    CHECK(run(&query, &answer, NULL) && answer.count == 1);
    CHECK(g_wires[1].values[VCP_BRIGHTNESS].current == 12);
    // The change names the monitor by its place among all, not among those that were asked.
    CHECK(answer.change_count == 1 && answer.changes[0].monitor == 1);
    CHECK(answer.changes[0].id == SETTING_BRIGHTNESS);
    CHECK_TEXT(text_of(answer_json(&g_arena, &answer)),
               "{\"ok\":true,\"items\":[{\"model\":\"unknown\",\"id\":\"bus6\",\"text\":\"+5\","
               "\"key\":\"brightness\",\"label\":\"Brightness\",\"code\":\"0x10\"}]}");
    CHECK_ROUND_TRIP(&answer);

    query = (Query){.kind = QUERY_SET, .set = {"mode", "cinema", false}};
    CHECK(run(&query, &answer, NULL) && answer.changes[0].effect.reach == REACH_PICTURE);

    static const struct {
        const char *key, *value;
    } BAD[] = {{"nonsense", "1"}, {"brightness", "x"}, {"firmware", "1"}, {"reset", "all"}};
    for (size_t i = 0; i < COUNT(BAD); i++) {
        query = (Query){.kind = QUERY_SET, .set = {BAD[i].key, BAD[i].value, false}};
        CHECK_CASE(!run(&query, &answer, &err) && !answer.change_count, BAD[i].key);
    }
}

// The first monitor was changed, although the whole thing failed: the app has to know.
static void test_half_done(void) {
    Query query = {.kind = QUERY_SET, .display = "all", .set = {"brightness", "60", false}};
    Answer answer;
    Err err;
    g_wires[1].is_stuck = true;
    CHECK(!run(&query, &answer, &err) && answer.count == 1 && answer.change_count == 1);
    CHECK(answer.changes[0].monitor == 0 && g_wires[0].values[VCP_BRIGHTNESS].current == 60);
    CHECK_TEXT(err.msg, "no answer to 0x10");
    g_wires[1].is_stuck = false;
}

static void test_apply_profile(void) {
    Query query = {.kind = QUERY_APPLY_PROFILE, .apply_profile = {"Night"}};
    Answer answer;
    Err err;
    CHECK(!run(&query, &answer, &err));
    CHECK_TEXT(err.msg, "profile 'Night' not found");

    Snapshot values = {0};
    snapshot_put(&values, VCP_BRIGHTNESS, 3);
    Profile night = profile_from("Night", &g_monitors[0].model, &values);
    CHECK(profile_save(&g_arena, &night, &err) != NULL);
    CHECK(run(&query, &answer, NULL) && answer.count == 1 && answer.applied[0].written == 1);
    CHECK(answer.change_count == 1 && answer.changes[0].id == SETTING_NONE
          && answer.changes[0].effect.reach == REACH_EVERYTHING);
    CHECK_TEXT(text_of(answer_json(&g_arena, &answer)),
               "{\"ok\":true,\"items\":[{\"model\":\"PG27AQDM\",\"id\":\"bus5\","
               "\"text\":\"applied profile 'Night' (1 settings)\","
               "\"profile\":\"Night\",\"applied\":1}]}");
    CHECK_ROUND_TRIP(&answer);
}

// ---- on the connection

static void test_queries_on_the_wire(void) {
    static const struct {
        Query query;
        const char *json;
    } CASES[] = {
        {{.kind = QUERY_MONITORS}, "{\"cmd\":\"list\"}"},
        {{.kind = QUERY_STATUS, .display = "all", .status = {true}},
         "{\"cmd\":\"status\",\"display\":\"all\",\"all\":true}"},
        {{.kind = QUERY_GET, .get = {"mode"}},
         "{\"cmd\":\"get\",\"display\":null,\"feature\":\"mode\"}"},
        {{.kind = QUERY_SET, .set = {"a\"b", "é", true}},
         "{\"cmd\":\"set\",\"display\":null,\"feature\":\"a\\\"b\",\"value\":\"é\",\"force\":true}"},
        {{.kind = QUERY_APPLY_PROFILE, .display = "1", .apply_profile = {"Night"}},
         "{\"cmd\":\"apply_profile\",\"display\":\"1\",\"name\":\"Night\"}"},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        Query got;
        CHECK_TEXT(text_of(query_json(&g_arena, &CASES[i].query)), CASES[i].json);
        CHECK_CASE(query_from_json(parsed(CASES[i].json), &got, NULL), CASES[i].json);
        CHECK_TEXT(text_of(query_json(&g_arena, &got)), CASES[i].json);
    }
}

static void test_wrong_queries(void) {
    static const char *const BAD[] = {
        "{}",
        "[]",
        "5",
        "{\"cmd\":5}",
        "{\"cmd\":\"reboot\"}",
        "{\"cmd\":\"get\"}",
        "{\"cmd\":\"get\",\"feature\":null}",
        "{\"cmd\":\"get\",\"feature\":\"x\",\"display\":1}",
        "{\"cmd\":\"set\",\"feature\":\"x\"}",
        "{\"cmd\":\"set\",\"feature\":\"x\",\"value\":40}",
        "{\"cmd\":\"set\",\"feature\":\"x\",\"value\":\"1\",\"force\":\"yes\"}",
        "{\"cmd\":\"status\",\"all\":1}",
        "{\"cmd\":\"apply_profile\"}",
    };
    for (size_t i = 0; i < COUNT(BAD); i++) {
        Query query;
        Err err;
        CHECK_CASE(!query_from_json(parsed(BAD[i]), &query, &err) && *err.msg, BAD[i]);
    }
    // What may be left out.
    Query query;
    CHECK(query_from_json(parsed("{\"cmd\":\"status\",\"new\":[1]}"), &query, NULL)
          && !query.status.all && !query.display);
}

static ReplyKind reply(const char *json, QueryKind asked, Answer *out, Err *err) {
    return answer_from_json(&g_arena, parsed(json), asked, out, err);
}

static void test_replies(void) {
    Answer answer;
    Err err;
    CHECK(reply("{\"ok\":false,\"error\":\"no monitor 7\"}", QUERY_GET, &answer, &err)
          == REPLY_REFUSES);
    CHECK_TEXT(err.msg, "no monitor 7");
    CHECK(reply("{\"ok\":false}", QUERY_GET, &answer, &err) == REPLY_REFUSES);
    CHECK_TEXT(err.msg, "daemon request failed");
    // From an app that is too old for the question.
    CHECK(reply("{\"ok\":false,\"error\":\"unknown variant `x`\"}", QUERY_GET, &answer, &err)
          == REPLY_IS_FROM_OLD_APP);

    // No answer to the question, so nothing is known about what was done.
    static const char *const SENSELESS[] = {
        "{}",
        "[]",
        "{\"ok\":1}",
        "{\"ok\":true,\"items\":{}}",
        "{\"ok\":true,\"items\":null}",
        "{\"ok\":true,\"items\":[5]}",
        "{\"ok\":true,\"items\":[{\"current\":70000}]}",
        "{\"ok\":true,\"items\":[{\"current\":-1}]}",
        "{\"ok\":true,\"items\":[{\"text\":null}]}",
        "{\"ok\":true,\"items\":[{\"on\":\"yes\"}]}",
        "{\"ok\":true,\"items\":[],\"error\":5}",
    };
    for (size_t i = 0; i < COUNT(SENSELESS); i++) {
        ReplyKind kind = reply(SENSELESS[i], QUERY_GET, &answer, &err);
        CHECK_CASE(kind == REPLY_REFUSES && str_ends(err.msg, "makes no sense"), SENSELESS[i]);
    }
    static const struct {
        QueryKind asked;
        const char *json;
    } OF_OTHERS[] = {
        {QUERY_MONITORS, "{\"ok\":true,\"monitors\":[{\"index\":0,\"model\":\"x\"}]}"},
        {QUERY_STATUS, "{\"ok\":true,\"statuses\":[{\"model\":\"x\",\"id\":\"y\","
                       "\"features\":[{\"max\":\"1\"}]}]}"},
        {QUERY_STATUS, "{\"ok\":true,\"statuses\":[{\"id\":\"y\"}]}"},
        {QUERY_APPLY_PROFILE, "{\"ok\":true,\"items\":[{\"applied\":-1}]}"},
    };
    for (size_t i = 0; i < COUNT(OF_OTHERS); i++) {
        ReplyKind kind = reply(OF_OTHERS[i].json, OF_OTHERS[i].asked, &answer, &err);
        CHECK_CASE(kind == REPLY_REFUSES, OF_OTHERS[i].json);
    }
}

static void test_sparse_replies(void) {
    Answer answer;
    CHECK(reply("{\"ok\":true}", QUERY_SET, &answer, NULL) == REPLY_ANSWERS && !answer.count);
    CHECK(reply("{\"ok\":true,\"new\":1}", QUERY_MONITORS, &answer, NULL) == REPLY_ANSWERS
          && !answer.count);
    // What is missing or null is as if there was nothing to say.
    CHECK(reply("{\"ok\":true,\"items\":[{},{\"key\":null,\"on\":false,\"current\":0}]}", QUERY_GET,
                &answer, NULL)
              == REPLY_ANSWERS
          && answer.count == 2);
    const SettingRow *rows = answer.settings;
    CHECK_TEXT(rows[0].text, "");
    CHECK(!rows[0].was_read && !rows[0].is_switch && !rows[0].key);
    CHECK(rows[1].was_read && rows[1].is_switch && !rows[1].is_on && !rows[1].key);
}

// Version 1.2.x leaves out what a profile did and what kind of monitor it is.
static void test_replies_of_old_apps(void) {
    Answer answer;
    CHECK(reply("{\"ok\":true,\"items\":[{\"model\":\"m\",\"id\":\"i\",\"text\":\"t\"}]}",
                QUERY_APPLY_PROFILE, &answer, NULL)
              == REPLY_ANSWERS
          && answer.count == 1);
    CHECK(!answer.applied[0].profile && answer.applied[0].written == -1);
    CHECK(reply("{\"ok\":true,\"statuses\":[{\"model\":\"PG27AQDM\",\"id\":\"i\"}]}", QUERY_STATUS,
                &answer, NULL)
              == REPLY_ANSWERS
          && answer.count == 1);
    CHECK_TEXT(answer.statuses[0].line, "Gaming");
    CHECK(answer.statuses[0].is_oled && !answer.statuses[0].count);
}

static void test_time_limits(void) {
    CHECK(query_time_limit_ms(QUERY_GET) == 8000 && query_time_limit_ms(QUERY_SET) == 8000);
    CHECK(query_time_limit_ms(QUERY_MONITORS) == 8000);
    CHECK(query_time_limit_ms(QUERY_STATUS) == 20000);
    CHECK(query_time_limit_ms(QUERY_APPLY_PROFILE) == 20000);
}

// ---- the report

static void test_report(void) {
    static const char *const PARTS[] = {
        "## Monitor Identity",
        "| Model | PG27AQDM |",
        "| Firmware | 105",
        "## Raw Capabilities\n\n```text\n(prot(monitor)",
        "| `0x10` | Brightness | `brightness` | 40 / 100 | 100 | `0x0028` (`0x00` / `0x28`) |",
        "## Vendor VCP Scan",
    };
    const char *report = device_report(&g_arena, &g_monitors[0]);
    for (size_t i = 0; i < COUNT(PARTS); i++)
        CHECK_CASE(strstr(report, PARTS[i]) != NULL, PARTS[i]);
    // It is for the public, so the serial number stays out.
    CHECK(!strstr(report, "S1"));
}

int main(void) {
    const char *home = use_private_home(&g_arena);
    static void (*const ON_MONITORS[])(void) = {
        test_list, test_get, test_status, test_set, test_half_done, test_apply_profile, test_report,
    };
    for (size_t i = 0; i < COUNT(ON_MONITORS); i++) {
        plug_in();
        ON_MONITORS[i]();
        unplug();
    }
    test_queries_on_the_wire();
    test_wrong_queries();
    test_replies();
    test_sparse_replies();
    test_replies_of_old_apps();
    test_time_limits();
    remove_folder(&g_arena, home);
    arena_release(&g_arena);
    return failures != 0;
}
