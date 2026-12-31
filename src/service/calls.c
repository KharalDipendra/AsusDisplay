// See calls.h.
#include "calls.h"
#include "change.h"
#include "remote/query.h"
#include "server.h"

typedef struct {
    MonitorHandle monitor;
    SettingId id;
    Effect effect;
} Written;

void calls_answer(Desk *d, Call *call) {
    Arena t = {0};
    Answer answer;
    Err err;
    if (call_is_abandoned(call)) {
        call_answer(call, NULL);
        return;
    }
    bool ok = query_run(&t, d->found, d->found_count, call_query(call), &answer, &err);

    // Following up may look for the monitors anew, which gives them other places.
    Written *written = NEW_ARRAY(&t, Written, answer.change_count);
    for (size_t i = 0; i < answer.change_count; i++) {
        const Change *change = &answer.changes[i];
        written[i] = (Written){
            .monitor = desk_handle(d, &d->found[change->monitor]),
            .id = change->id,
            .effect = change->effect,
        };
    }

    // The tool gets its answer first: it waits, and reading back takes a while.
    call_answer(call, ok ? answer_json(&t, &answer) : answer_error_json(&t, err.msg));
    for (size_t i = 0; i < answer.change_count; i++)
        change_follow_up(d, written[i].monitor, written[i].id, &written[i].effect);
    arena_release(&t);
}
