// What a frame consists of, and how each kind of shape is painted.
#pragma once
#include "canvas.h"
#include "base/types.h"

// Pixels; the picture is compared in squares of this size.
#define TILE 64

typedef enum { SHAPE_BOX, SHAPE_SHADOW, SHAPE_ICON, SHAPE_TEXT } ShapeKind;

typedef struct {
    Rect at;
    BoxPaint paint;
} BoxShape;
typedef struct {
    // The box that casts it.
    Rect at;
    float blur;
    Color color;
} ShadowShape;
typedef struct {
    Rect at;
    Icon icon;
    Color color;
} IconDrawing;
typedef struct {
    const TextLine *line;
    // Glyphs.
    int start, end;
    // Of the first one.
    float x;
    int baseline;
    Color color;
} TextShape;

typedef struct {
    ShapeKind kind;
    // The pixels it may touch, clips included.
    Rect area;
    union {
        BoxShape box;
        ShadowShape shadow;
        IconDrawing icon;
        TextShape text;
    };
} Shape;

// How much a rounded corner takes away from each pixel of its square, 0 to 255, for the top left
// corner.
typedef struct {
    float radius;
    int size;
    // size * size of them.
    u8 *loss;
} Corner;
// There are about a dozen for each scale of the window, so all of them are kept.
typedef struct {
    Corner *at;
    size_t count, room;
} CornerCache;
void corner_cache_free(CornerCache *cache);

// How dark or bright colours change the look of thin shapes; see paint_mask.c.
typedef struct {
    bool known;
    Color color;
    bool subpixel;
    // Red, green and blue; only the first when `subpixel` is not set.
    u8 channel[3][256];
} Contrast;
typedef struct {
    Contrast at[16];
    // To be replaced.
    size_t next;
} ContrastCache;

// Each paints the part of the shape that is in `area`, which is inside the picture.
void paint_box(const BoxShape *box, CornerCache *corners, Picture picture, Rect area);
void paint_shadow(const ShadowShape *shadow, Picture picture, Rect area);
void paint_icon(const IconDrawing *icon, IconCache *icons, ContrastCache *contrasts,
                Picture picture, Rect area);
void paint_text(const TextShape *text, TextEngine *engine, ContrastCache *contrasts,
                Picture picture, Rect area);

static inline u32 *picture_row(Picture picture, int y) {
    return picture.pixels + (size_t)y * (size_t)picture.stride;
}
