// The local socket on which the command-line tool and a second start of the app reach the one that
// runs. It has a thread of its own, which turns every question of the tool into a request for the
// service and waits for the answer.
//
// It serves one caller at a time, who sends one line:
//   AUTH token PING                  answered with OK
//   AUTH token SHOW [m=1] [p=page]   brings the window to the front, answered with OK
//   AUTH token CLI {"cmd": ...}      a question of the tool, answered with one line of JSON
// Anybody else gets no answer. remote/connection.h has the other end.
#pragma once
#include "channel.h"
#include "remote/query.h"

// Asks an app that runs already to show itself. True when there is one. `monitor` may be
// NO_MONITOR, `page` NULL. Without `show` it is only asked whether it is there.
bool server_show_running(int monitor, const char *page, bool show);
void server_start(void);
// To be called after service_stop(), so that a question under way still gets its answer. This tells
// whoever waits that there is none.
void server_stop(void);

// ---- for the service, which has to answer every REQUEST_CALL once

const Query *call_query(const Call *call);
// Nobody waits for the answer any more. Then the question must not be carried out: the caller was
// told that it failed.
bool call_is_abandoned(const Call *call);
// The call is gone afterwards. NULL when there will be no answer.
void call_answer(Call *call, const Json *answer);

// ---- for the tests as well

// "SHOW", "SHOW 2" or "SHOW m=2 p=profiles". What is not given is NO_MONITOR and NULL.
bool show_command_parse(Arena *a, const char *command, MonitorHandle *monitor, const char **page);
