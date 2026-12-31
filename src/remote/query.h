// What the command-line tool can ask of a set of monitors, and the answers. The tool runs a query
// on monitors it opens itself, or sends it to the app that is running (connection.h). Either way it
// gets the same Answer and prints it with the same code.
#pragma once
#include "base/json.h"
#include "monitor/monitor.h"

typedef enum {
    QUERY_MONITORS,
    QUERY_STATUS,
    QUERY_GET,
    QUERY_SET,
    QUERY_APPLY_PROFILE,
} QueryKind;
typedef struct {
    QueryKind kind;
    // Which monitors, as monitors_select() takes it. NULL for the first.
    const char *display;
    union {
        struct {
            // Also what a monitor does not have, with the reason.
            bool all;
        } status;
        // The words of the user: a key may be wrong, and what a value means depends on the monitor.
        struct {
            const char *key;
        } get;
        struct {
            const char *key, *value;
            bool force;
        } set;
        struct {
            const char *name;
        } apply_profile;
    };
} Query;

// How long the app may take over it before the tool gives up on an answer.
u32 query_time_limit_ms(QueryKind kind);

// ---- answers. Texts are NULL when there is nothing to say

typedef struct {
    size_t index;
    const char *id, *model, *connector, *manufacturer, *serial, *line;
    bool is_asus, is_oled;
} MonitorRow;

// One setting as one monitor has it.
typedef struct {
    // `code` is written as "0x10".
    const char *id, *model, *key, *label, *group, *code;
    // The value in words. After a change those are the words of the user.
    const char *text;
    // Why it could not be read.
    const char *error;
    // The rest is only known of a value that was read.
    bool was_read;
    u16 current, max;
    // It cannot be used now. `text` says why.
    bool is_locked;
    // Of a switch.
    bool is_switch, is_on;
    // Of a choice: its name.
    const char *selected;
} SettingRow;

typedef struct {
    const char *id, *model, *connector, *line;
    bool is_oled;
    SettingRow *settings;
    size_t count;
} StatusRow;

typedef struct {
    const char *id, *model;
    // What was done, in words. An app of version 1.2.x tells no more than that.
    const char *text;
    const char *profile;
    // How many values were written. -1 when it is not known.
    int written;
} AppliedRow;

// What a query changed. For the app, which has to read those settings again.
typedef struct {
    // Index into the monitors the query ran on.
    size_t monitor;
    // SETTING_NONE for a whole profile.
    SettingId id;
    Effect effect;
} Change;

// One row for each monitor that was asked.
typedef struct {
    QueryKind kind;
    size_t count;
    union {
        MonitorRow *monitors;
        StatusRow *statuses;
        // Of QUERY_GET and QUERY_SET.
        SettingRow *settings;
        AppliedRow *applied;
    };
    Change *changes;
    size_t change_count;
} Answer;

// When it fails, `out` has what the monitors before the failing one answered, `changes` above all.
bool query_run(Arena *a, Monitor *monitors, size_t count, const Query *query, Answer *out,
               Err *err);

// ---- on the connection (query_json.c). The format is that of version 1.2.x

Json *query_json(Arena *a, const Query *query);
bool query_from_json(const Json *json, Query *out, Err *err);

Json *answer_json(Arena *a, const Answer *answer);
Json *answer_error_json(Arena *a, const char *message);

typedef enum {
    REPLY_ANSWERS,
    // The app could not do it, or what it says is no answer. The reason is in `err`.
    REPLY_REFUSES,
    // The app is too old for the question, and did nothing.
    REPLY_IS_FROM_OLD_APP,
} ReplyKind;
// `asked` is the kind of the query it should answer.
ReplyKind answer_from_json(Arena *a, const Json *json, QueryKind asked, Answer *out, Err *err);
