// What becomes of a command line: the command and its arguments, or a complaint.
#include "check.h"
#include "base/console.h"
#include "base/str_list.h"
#include "cli/args.h"
#include "cli/grammar.h"
#include <stdarg.h>
#include <string.h>

static Arena g_arena;
// For a loop over cases: says which one.
#define CHECK_CASE(ok, name) check(__FILE__, __LINE__, ok, name)

// ---- in place of the console: keeps what was printed

static char g_out[16384], g_err[16384];

static char *end_of(char *stream, size_t *room) {
    size_t len = strlen(stream);
    *room = sizeof g_out - len;
    return stream + len;
}
void out_puts(const char *s) {
    out_fmt("%s", s);
}
void out_fmt(const char *fmt, ...) {
    size_t room;
    char *end = end_of(g_out, &room);
    va_list args;
    va_start(args, fmt);
    vsnprintf(end, room, fmt, args);
    va_end(args);
}
void err_fmt(const char *fmt, ...) {
    size_t room;
    char *end = end_of(g_err, &room);
    va_list args;
    va_start(args, fmt);
    vsnprintf(end, room, fmt, args);
    va_end(args);
}
bool out_flush(void) {
    return true;
}
bool stream_write(Stream stream, const char *bytes, size_t len) {
    size_t room;
    char *end = end_of(stream == STREAM_OUT ? g_out : g_err, &room);
    snprintf(end, room, "%.*s", (int)len, bytes);
    return true;
}

// ---- helpers

// Words are separated by one space; a word cannot hold one.
static bool parse(const char *line, Command *out, int *exit_code) {
    StrList words = str_split(
        &g_arena, *line ? str_fmt(&g_arena, "asusdisplay %s", line) : "asusdisplay", ' ');
    *g_out = *g_err = 0;
    *exit_code = -1;
    return args_parse(&g_arena, (const char *const *)words.at, words.len, out, exit_code);
}

static Command command(const char *line) {
    Command c = {0};
    int exit_code;
    CHECK_CASE(parse(line, &c, &exit_code), line);
    CHECK_CASE(!*g_out && !*g_err, line);
    return c;
}

// ---- tests

static void test_what_every_command_takes(void) {
    Command c = command("list");
    CHECK(c.id == CMD_LIST && c.query.kind == QUERY_MONITORS && !c.display && !c.json);
    CHECK(c.ddc.bus == -1 && c.ddc.sleep_multiplier == 1.0 && !c.ddc.no_cache && !c.ddc.verbose);

    static const char *const LINES[] = {
        "-d all --json --no-cache -v --bus 7 --sleep-mult 0.5 status",
        "status --display all --json --no-cache --verbose -b7 --sleep-mult=0.5",
        "--json status -dall -vb=7 --no-cache --sleep-mult 0.5",
    };
    for (size_t i = 0; i < COUNT(LINES); i++) {
        c = command(LINES[i]);
        CHECK_CASE(c.id == CMD_STATUS && str_eq(c.display, "all") && c.json, LINES[i]);
        CHECK_CASE(c.ddc.bus == 7 && c.ddc.sleep_multiplier == 0.5, LINES[i]);
        CHECK_CASE(c.ddc.no_cache && c.ddc.verbose, LINES[i]);
    }
}

static void test_queries(void) {
    Command c = command("-d 1 get brightness");
    CHECK(c.id == CMD_GET && c.query.kind == QUERY_GET);
    CHECK_TEXT(c.query.get.key, "brightness");
    CHECK_TEXT(c.display, "1");

    // What starts with a minus and a digit is a value, and so is everything after "--".
    static const struct {
        const char *line, *value;
    } SETS[] = {{"set volume -5", "-5"}, {"set volume +5", "+5"}, {"set volume -- --x", "--x"}};
    for (size_t i = 0; i < COUNT(SETS); i++) {
        c = command(SETS[i].line);
        CHECK_CASE(c.id == CMD_SET && !c.query.set.force, SETS[i].line);
        CHECK_TEXT(c.query.set.value, SETS[i].value);
    }
    CHECK(command("set volume 5 --force").query.set.force);
    CHECK(command("status --all").query.status.all && !command("status").query.status.all);
    c = command("profile apply Night");
    CHECK(c.id == CMD_PROFILE_APPLY && c.query.kind == QUERY_APPLY_PROFILE);
    CHECK_TEXT(c.query.apply_profile.name, "Night");
}

static void test_arguments_of_their_own(void) {
    Command c = command("raw 0x10");
    CHECK(c.id == CMD_RAW && !c.raw.value);
    CHECK_TEXT(command("raw 0x10 40").raw.value, "40");
    c = command("profile export Night a.json --dwc");
    CHECK(c.id == CMD_PROFILE_EXPORT && c.profile_export.for_displaywidget);
    CHECK_TEXT(c.profile_export.file, "a.json");
    c = command("os rotate 270");
    CHECK(c.id == CMD_OS_ROTATE && c.os_rotate.degrees == 270);
    c = command("lightbar white 80 6500");
    CHECK(c.id == CMD_LIGHTBAR_WHITE && c.lightbar_white.brightness == 80
          && c.lightbar_white.kelvin == 6500);
    c = command("update --check");
    CHECK(c.id == CMD_UPDATE && c.update.only_check);
}

static void test_mistakes(void) {
    // The line and what the complaint has to contain.
    static const struct {
        const char *line, *complaint;
    } CASES[] = {
        {"", "Usage: asusdisplay [OPTIONS] <COMMAND>"},
        {"profile", "Usage: asusdisplay profile [OPTIONS] <COMMAND>"},
        {"lst", "a similar subcommand exists: 'list'"},
        {"list more", "unexpected argument 'more' found"},
        {"get", "<FEATURE>"},
        {"list --jsn", "a similar argument exists: '--json'"},
        {"list --json --json", "cannot be used multiple times"},
        {"list --json=1", "unexpected value '1' for '--json' found"},
        {"list -b x", "invalid value 'x' for '--bus <BUS>'"},
        {"os rotate 70000", "invalid value '70000'"},
        {"-d", "a value is required for '--display <DISPLAY>'"},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        Command c;
        int exit_code;
        CHECK_CASE(!parse(CASES[i].line, &c, &exit_code) && exit_code == 2, CASES[i].line);
        CHECK_CASE(!*g_out && strstr(g_err, CASES[i].complaint), g_err);
    }
}

static void test_help(void) {
    static const struct {
        const char *line, *text;
    } CASES[] = {
        {"--version", "asusdisplay "},
        {"--help", "Usage: asusdisplay "},
        {"help", "Usage: asusdisplay "},
        {"help set", "Usage: asusdisplay set "},
        {"set --help", "--force"},
        {"help profile save", "profile save"},
        {"get -h", "Usage: asusdisplay get "},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        Command c;
        int exit_code;
        CHECK_CASE(!parse(CASES[i].line, &c, &exit_code) && exit_code == 0, CASES[i].line);
        CHECK_CASE(!*g_err && strstr(g_out, CASES[i].text), g_out);
    }
}

// A Command has room for MAX_ARGUMENTS values, and the table of commands is free to name more.
static void test_room_for_arguments(const Syntax *s) {
    CHECK_CASE(s->argument_count <= MAX_ARGUMENTS, s->name);
    for (const Syntax *child = s->children; child && child->name; child++)
        test_room_for_arguments(child);
}

int main(void) {
    test_room_for_arguments(&ROOT);
    test_what_every_command_takes();
    test_queries();
    test_arguments_of_their_own();
    test_mistakes();
    test_help();
    arena_release(&g_arena);
    return failures != 0;
}
