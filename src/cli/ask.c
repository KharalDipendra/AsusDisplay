// List, status, get, set and profile apply. When the app is running it does the work, so that the
// two never talk to a monitor at the same time. Otherwise it is done here.
#include "answer.h"
#include "commands.h"
#include "output.h"
#include "monitor/finder.h"
#include "remote/connection.h"

// All rows at once, whether they are from here or from the app.
static void print_rows(Arena *a, const Command *c, const Answer *answer) {
    if (!c->json) {
        print_answer(answer);
        return;
    }
    Json *rows = all_rows_json(a, answer);
    if (answer->kind == QUERY_MONITORS)
        print_json(a, rows);
    else if (answer->count)
        print_one_or_all(a, rows);
}

// ---- in the app

// The app decides itself which bus to use and how long to wait, so with such wishes it is not
// asked.
static bool may_use_app(const DdcOptions *wishes) {
    return wishes->bus < 0 && !wishes->no_cache && !wishes->verbose
           && wishes->sleep_multiplier == 1.0;
}

typedef enum {
    APP_ANSWERED,
    APP_FAILED,
    // None runs, or it is not asked. The monitors are free for the tool.
    NO_APP,
} AppResult;

static AppResult ask_app(Arena *a, const Command *c, Err *err) {
    Query query = c->query;
    Answer answer;
    Json *json;
    if (!may_use_app(&c->ddc)) return NO_APP;
    query.display = c->display;
    switch (ipc_request(a, query_json(a, &query), query_time_limit_ms(query.kind) + IPC_MARGIN_MS,
                        &json)) {
    case IPC_ANSWERED: break;
    case IPC_NOT_RUNNING: return NO_APP;
    case IPC_NO_ANSWER:
        // It may still be at work, so its monitors are left alone.
        fail(err, "the running app gave no answer");
        return APP_FAILED;
    }
    switch (answer_from_json(a, json, query.kind, &answer, err)) {
    case REPLY_ANSWERS: break;
    case REPLY_REFUSES: return APP_FAILED;
    case REPLY_IS_FROM_OLD_APP: return NO_APP;
    }
    print_rows(a, c, &answer);
    return APP_ANSWERED;
}

// ---- here

static bool list_monitors(Arena *a, const Command *c, Err *err) {
    size_t count;
    Answer answer;
    Monitor *monitors = open_monitors(a, c, &count, err);
    if (!monitors) return false;
    bool ok = query_run(a, monitors, count, &c->query, &answer, err);
    if (ok) print_rows(a, c, &answer);
    monitors_close(monitors, count);
    return ok;
}

// One monitor at a time, so that each is shown as soon as it has answered.
static bool ask_monitor(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    Answer answer;
    if (!query_run(a, m, 1, &c->query, &answer, err)) return false;
    if (c->json)
        *result = answer_row_json(a, &answer, 0);
    else
        print_answer(&answer);
    return true;
}

bool ask(Arena *a, const Command *c, Err *err) {
    switch (ask_app(a, c, err)) {
    case APP_ANSWERED: return true;
    case APP_FAILED: return false;
    case NO_APP: break;
    }
    if (c->query.kind == QUERY_MONITORS) return list_monitors(a, c, err);
    return on_monitors(a, c, ask_monitor, err);
}
