// Other programs that this one runs.
//
// Arguments are a list that ends with NULL and go to the program as they are. No shell reads them.
#pragma once
#include "arena.h"
#include "error.h"

typedef struct {
    // What the program returned, or -1 if it could not be started or did not end by itself.
    int code;
    char *out;
} ProcResult;

// Runs a program and collects what it writes to stdout, until it has ended and nothing it started
// can write any more. After `timeout_ms` all of them are killed; 0 is no limit.
ProcResult proc_run(Arena *a, const char *const *argv, u32 timeout_ms);

// For small tools that answer at once: the trimmed output, or NULL unless the tool returned 0.
char *run_command(Arena *a, const char *const *argv);

// Starts a program that goes on by itself.
bool proc_spawn(const char *const *argv, Err *err);

// Whether there is a program of this name on PATH.
bool program_exists(const char *name);
