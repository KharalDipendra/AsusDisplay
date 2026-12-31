// Shared ground for every module: integer types, arena memory, text building, errors, files, time and threads.
//
// House rules
//   * Strings are NUL-terminated UTF-8. Paths too: they are converted to UTF-16 only at the Win32 call.
//   * Anything whose size is not known up front lives in an Arena that the caller passes in. Nothing else is heap-allocated
//     behind your back, and there is no per-object free: an arena is reset or released as a whole.
//   * A function that can fail returns bool (or a pointer) and writes the reason to an Err. The text is shown to people as is.
#pragma once
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "../version.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define CLAMP(x, lo, hi) ((x) < (lo) ? (lo) : (x) > (hi) ? (hi) : (x))
#define PRINTF(fmt, args) __attribute__((format(gnu_printf, fmt, args)))
#define UNUSED __attribute__((unused))

// ---------------------------------------------------------------- errors

typedef struct { char msg[512]; } Err;
// Writes the message and returns false, so a failing path reads `return fail(err, "...")`. `err` may be NULL.
bool fail(Err *err, const char *fmt, ...) PRINTF(2, 3);
// Puts "context: " in front of the message already in `err`.
bool fail_context(Err *err, const char *fmt, ...) PRINTF(2, 3);
// "what: No such file or directory (os error 2)". `code` is errno on Linux, GetLastError() on Windows; `what` may be NULL.
bool fail_system(Err *err, const char *what, int code);
int system_error(void);                                      // that code, for the call that has just failed

// ---------------------------------------------------------------- arena

typedef struct ArenaBlock ArenaBlock;
typedef struct { ArenaBlock *head; } Arena;                 // zero-initialised is ready to use
typedef struct { ArenaBlock *block; size_t used; } ArenaMark;

void *arena_alloc(Arena *a, size_t size);                   // zeroed, 16-byte aligned, never NULL
ArenaMark arena_mark(const Arena *a);
void arena_rewind(Arena *a, ArenaMark mark);
void arena_reset(Arena *a);                                 // keeps one block for reuse
void arena_release(Arena *a);                               // gives everything back
#define NEW(arena, T) ((T *)arena_alloc((arena), sizeof(T)))
#define NEW_ARRAY(arena, T, n) ((T *)arena_alloc((arena), sizeof(T) * (size_t)(n)))

// ---------------------------------------------------------------- text

char *str_dup(Arena *a, const char *s);
char *str_dupn(Arena *a, const char *s, size_t n);
char *str_fmt(Arena *a, const char *fmt, ...) PRINTF(2, 3);
char *str_trim(Arena *a, const char *s);                    // copy without leading and trailing white space
char *str_lower(Arena *a, const char *s);                   // ASCII only
char *str_replace(Arena *a, const char *s, const char *from, const char *to);
bool str_eq(const char *a, const char *b);                  // NULL equals only NULL
bool str_eqi(const char *a, const char *b);                 // ASCII case-insensitive
int str_cmpi(const char *a, const char *b);
bool str_starts(const char *s, const char *prefix);
bool str_startsi(const char *s, const char *prefix);
bool str_ends(const char *s, const char *suffix);
bool str_endsi(const char *s, const char *suffix);
const char *str_findi(const char *haystack, const char *needle);  // ASCII case-insensitive strstr; NULL for an empty needle
static inline bool str_empty(const char *s) { return !s || !*s; }
static inline bool is_space(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
static inline bool is_digit(int c) { return c >= '0' && c <= '9'; }
static inline int hex_digit(int c) {                        // -1 for anything else
    return is_digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
static inline int to_lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static inline int to_upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
bool is_blank(const char *s);                               // NULL, empty or only white space
bool str_is(const char *s, const char *word);               // the same text, apart from ASCII case and white space around `s`
void copy_text(char *dst, size_t cap, const char *src);     // strncpy that always terminates and never splits a UTF-8 character
u32 utf8_next(const char **p);                              // decodes one character and advances; U+FFFD on bad input, 0 at the end
int utf8_put(char out[4], u32 cp);                          // returns the number of bytes written
size_t utf8_len(const char *s);                             // characters, not bytes
char *utf8_clean(Arena *a, const u8 *bytes, size_t n);      // copy with invalid sequences replaced by U+FFFD; stops at NUL

// Growing text. Zero-initialise with an arena: Buf b = {.arena = a};
typedef struct { Arena *arena; char *ptr; size_t len, cap; } Buf;
void buf_putn(Buf *b, const void *bytes, size_t n);
void buf_puts(Buf *b, const char *s);
void buf_putc(Buf *b, char c);
void buf_fmt(Buf *b, const char *fmt, ...) PRINTF(2, 3);
void buf_vfmt(Buf *b, const char *fmt, va_list args);
char *buf_str(Buf *b);                                      // NUL-terminated, never NULL

// A growing list of strings.
typedef struct { Arena *arena; const char **at; size_t len, cap; } StrList;
void list_push(StrList *l, const char *s);
char *list_join(Arena *a, const StrList *l, const char *sep);
bool list_has(const StrList *l, const char *s);
void list_sort(StrList *l);                                 // by bytes
StrList str_split(Arena *a, const char *s, char sep);       // always at least one element, like Rust's split

// Strict numbers: decimal with an optional minus, or unsigned 0x hex. No plus sign, no trailing text.
bool parse_number(const char *s, i64 *out);
bool parse_bool(const char *s, bool *out);                  // on/1/true/yes and off/0/false/no
bool parse_double(const char *s, double *out);              // full-string decimal, locale-independent
double read_double(const char *s, char **end);              // strtod, but faster for numbers like "0.4124"

// ---------------------------------------------------------------- time

u64 now_ms(void);                                           // monotonic
u64 now_us(void);                                           // monotonic
i64 unix_time(void);                                        // seconds since 1970
void sleep_ms(u32 ms);
typedef struct { int year, month, day, hour, minute, second, weekday; } LocalTime;  // weekday 0 = Sunday
LocalTime local_time(void);

// ---------------------------------------------------------------- files

typedef struct { u8 *ptr; size_t len; } Bytes;
bool utf8_valid(const Bytes *text);                         // well-formed UTF-8 with no NUL in it
char *read_text(Arena *a, const char *path);                // NULL when the file cannot be read
bool read_bytes(Arena *a, const char *path, Bytes *out, Err *err);  // a NUL that `len` does not count follows the last byte
bool write_bytes(const char *path, const void *data, size_t len, Err *err);
bool write_text(const char *path, const char *text, Err *err);
bool write_atomic(const char *path, const void *data, size_t len, bool private_file, Err *err);  // temp file + rename, 0600 if private
bool save_text(const char *path, const char *text, Err *err);  // keeps the old file whole until the new one is complete
bool path_exists(const char *path);
bool path_is_dir(const char *path);
bool path_is_file(const char *path);
bool make_dirs(const char *path, Err *err);                 // like mkdir -p; the error starts with the path
bool remove_file(const char *path);
bool rename_file(const char *from, const char *to);         // replaces `to`
char *path_join(Arena *a, const char *dir, const char *name);
const char *path_name(const char *path);                    // text after the last separator
char *path_folder(Arena *a, const char *path);              // text before the last separator, "/" for the root; empty without one
StrList list_dir(Arena *a, const char *path);               // names only, sorted, without . and ..
const char *env_get(Arena *a, const char *name);            // NULL when unset or empty
const char *const *program_arguments(Arena *a, int *count, char **argv);  // what main() got, in UTF-8 on Windows too
char *exe_path(Arena *a);                                   // full path of the running program
char *temp_dir(Arena *a);
bool random_bytes(void *out, size_t n);                     // from the operating system's generator

// ---------------------------------------------------------------- child processes

typedef struct { int code; char *out; } ProcResult;         // code -1: could not start or was killed
// Runs a program directly (no shell), closed stdin, stderr discarded, until it and whatever it started have closed stdout. After
// timeout_ms (0 = no limit) all of them are killed.
ProcResult proc_run(Arena *a, const char *const *argv, u32 timeout_ms);
bool proc_spawn(const char *const *argv, Err *err);         // detached, not waited for
bool program_exists(const char *name);                      // on PATH

// ---------------------------------------------------------------- output

void out_puts(const char *s);                               // stdout, buffered; UTF-16 on a Windows console
void out_fmt(const char *fmt, ...) PRINTF(1, 2);
bool out_flush(void);                                       // false once stdout is closed
void err_fmt(const char *fmt, ...) PRINTF(1, 2);            // stderr, unbuffered
typedef enum { STREAM_OUT = 1, STREAM_ERR = 2 } Stream;     // the numbers of these files on Linux
bool stream_write(Stream s, const char *bytes, size_t len);  // what the functions above end in
#ifndef _WIN32
bool write_fd(int fd, const void *bytes, size_t len);       // all of it, or false with the reason in errno
#endif

// ---------------------------------------------------------------- threads

#ifdef _WIN32
typedef struct { void *p; } Mutex;                          // SRWLOCK
typedef struct { void *p; } Cond;                           // CONDITION_VARIABLE
typedef void *Thread;                                       // HANDLE
#define MUTEX_INIT {0}
#define COND_INIT {0}
#else
#include <pthread.h>
typedef pthread_mutex_t Mutex;
typedef pthread_cond_t Cond;
typedef pthread_t Thread;
#define MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
#define COND_INIT PTHREAD_COND_INITIALIZER
#endif
void mutex_init(Mutex *m);
void mutex_lock(Mutex *m);
void mutex_unlock(Mutex *m);
void cond_init(Cond *c);
void cond_signal(Cond *c);
void cond_wait(Cond *c, Mutex *m, u32 timeout_ms);          // 0 = wait for ever; may wake early
bool thread_start(Thread *t, void (*fn)(void *), void *arg);
void thread_join(Thread t);
void thread_detach(Thread t);

#ifdef _WIN32
#include <wchar.h>
wchar_t *utf16(Arena *a, const char *s);
const wchar_t *wide_path(const char *path);                 // for a Win32 call: also works for long ones. Valid until the next call
char *utf8_from16(Arena *a, const wchar_t *w);
char *utf8_from16n(Arena *a, const wchar_t *w, size_t n);
#endif
