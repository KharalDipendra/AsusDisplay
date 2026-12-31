// What the name of a model tells about a monitor.
#pragma once
#include "base/types.h"

typedef enum { LINE_GAMING, LINE_MAINSTREAM, LINE_PORTABLE, LINE_PROART, LINE_UNKNOWN } ProductLine;

typedef struct {
    // As the monitor gives it.
    const char *name;
    ProductLine line;
    bool is_oled;
    // A dock for a spatial display (AirVision).
    bool is_dock;
    bool is_self_calibrating;
    // Its usage time is in minutes. Most give hours.
    bool counts_minutes;
    // The bits below that apply. Tables say with them which models a row is for.
    u16 traits;
} Model;

// A model has one of the first seven, and one of the last two unless it is a ProArt.
enum {
    GAMING = 1 << 0,
    DOCK = 1 << 1,
    MAINSTREAM = 1 << 2,
    PORTABLE = 1 << 3,
    PROART = 1 << 4,
    UNKNOWN_LINE = 1 << 5,
    // A dock whose name, "R1_D", is too short to tell its line.
    SHORT_DOCK = 1 << 6,
    // How its menu names colour temperatures: "Warm", or "6500K".
    NAMES_WARMTH = 1 << 7,
    NAMES_KELVIN = 1 << 8,

    ANY_DOCK = DOCK | SHORT_DOCK,
    ALL_MODELS = GAMING | DOCK | MAINSTREAM | PORTABLE | PROART | UNKNOWN_LINE | SHORT_DOCK,
    NOT_PROART = ALL_MODELS & ~PROART,
    NOT_DOCK = ALL_MODELS & ~ANY_DOCK,
};

// `name` is kept, not copied.
Model model_from_name(const char *name);
// The same model, whatever the case, the brand in front and the spaces behind.
bool model_is(const char *name, const char *other);
// Without "ASUS " or "ROG " in front. Points into `name`.
const char *model_without_brand(const char *name);
const char *product_line_name(ProductLine line);
