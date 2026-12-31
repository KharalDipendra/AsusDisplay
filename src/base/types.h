// The integer types and the handful of macros that every file uses.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;

// Raw data, such as the contents of a file.
typedef struct {
    u8 *ptr;
    size_t len;
} Bytes;

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define CLAMP(x, lo, hi) ((x) < (lo) ? (lo) : (x) > (hi) ? (hi) : (x))

// Has the compiler check arguments against a printf format. Both numbers count parameters from 1.
#define PRINTF(format_at, args_at) __attribute__((format(gnu_printf, format_at, args_at)))
#define UNUSED __attribute__((unused))
