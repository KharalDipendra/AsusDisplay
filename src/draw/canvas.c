// Writes down the shapes of a frame, finds the tiles that look different from the last frame and
// has them painted.
#include "canvas.h"
#include "shapes.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CLIPS 32
#define MAX_COVERS 32

// A large part of a shape through which nothing can be seen.
typedef struct {
    size_t shape;
    Rect at;
} Cover;

struct Canvas {
    int width, height;
    Shape *shapes;
    size_t shape_count, shape_room;
    // Each is inside the one before; the first is the whole picture.
    Rect clips[MAX_CLIPS];
    int clip_count;

    // What each tile shows, as a hash over the shapes that touch it, in this and the last frame.
    u64 *tiles, *last_tiles;
    int columns, rows;
    // As many as there are tiles.
    Rect *changed;
    bool resized;

    // What hides the most of the shapes below it, from the bottom up.
    Cover covers[MAX_COVERS];
    size_t cover_count;

    // What painting needs again and again.
    TextEngine *text;
    IconCache icons;
    CornerCache corners;
    ContrastCache contrasts;
};

static void *grown(void *old, size_t bytes) {
    void *more = realloc(old, bytes);
    if (!more) abort();
    return more;
}

Canvas *canvas_new(TextEngine *text) {
    Canvas *c = calloc(1, sizeof *c);
    if (!c) abort();
    c->text = text;
    return c;
}

void canvas_free(Canvas *c) {
    if (!c) return;
    icon_cache_clear(&c->icons);
    corner_cache_free(&c->corners);
    free(c->shapes);
    free(c->tiles);
    free(c->last_tiles);
    free(c->changed);
    free(c);
}

// ---- writing down

static void resize(Canvas *c, int width, int height) {
    c->width = width;
    c->height = height;
    c->columns = (width + TILE - 1) / TILE;
    c->rows = (height + TILE - 1) / TILE;
    c->resized = true;
    size_t count = (size_t)MAX(c->columns * c->rows, 1);
    c->tiles = grown(c->tiles, count * sizeof(u64));
    c->last_tiles = grown(c->last_tiles, count * sizeof(u64));
    c->changed = grown(c->changed, count * sizeof(Rect));
}

void canvas_begin(Canvas *c, int width, int height) {
    if (c->width != width || c->height != height) resize(c, width, height);
    c->shape_count = 0;
    c->clip_count = 1;
    c->clips[0] = (Rect){0, 0, width, height};
}

void canvas_clip(Canvas *c, Rect r) {
    if (c->clip_count == MAX_CLIPS) abort();
    c->clips[c->clip_count] = rect_intersect(c->clips[c->clip_count - 1], r);
    c->clip_count++;
}

void canvas_unclip(Canvas *c) {
    c->clip_count--;
}

// `bounds`: the pixels the shape would touch without clips.
static void add_shape(Canvas *c, Shape shape, Rect bounds) {
    shape.area = rect_intersect(bounds, c->clips[c->clip_count - 1]);
    if (!shape.area.w || !shape.area.h) return;
    if (c->shape_count == c->shape_room) {
        c->shape_room = MAX(2 * c->shape_room, 256);
        c->shapes = grown(c->shapes, c->shape_room * sizeof(Shape));
    }
    c->shapes[c->shape_count++] = shape;
}

void draw_box(Canvas *c, Rect r, BoxPaint paint) {
    if (!color_visible(paint.border)) paint.border_width = 0;
    if (!color_visible(paint.fill) && !paint.border_width) return;
    paint.radius = MIN(paint.radius, 0.5f * (float)MIN(r.w, r.h));
    add_shape(c, (Shape){.kind = SHAPE_BOX, .box = {r, paint}}, r);
}

void draw_shadow(Canvas *c, Rect r, float blur, Color color) {
    if (!color_visible(color)) return;
    int reach = (int)ceilf(1.5f * blur); // three standard deviations
    add_shape(c, (Shape){.kind = SHAPE_SHADOW, .shadow = {r, blur, color}},
              rect_inset(r, -reach, -reach));
}

void draw_icon(Canvas *c, Icon icon, int x, int y, int size, Color color) {
    if (!color_visible(color) || icon == ICON_NONE) return;
    Rect at = {x, y, size, size};
    add_shape(c, (Shape){.kind = SHAPE_ICON, .icon = {at, icon, color}}, at);
}

void draw_text(Canvas *c, const TextLine *line, int start, int end, float x, int baseline,
               Color color) {
    if (start >= end || !color_visible(color)) return;
    // Letters lean out of their own width and height.
    int spare = (int)ceilf(0.5f * line->size) + 1, above = (int)ceilf(1.25f * line->size) + 1;
    int width = (int)ceilf(text_x(line, end) - text_x(line, start));
    Rect bounds = {(int)floorf(x) - spare, baseline - above, width + 2 * spare, above + spare};
    add_shape(c, (Shape){.kind = SHAPE_TEXT, .text = {line, start, end, x, baseline, color}},
              bounds);
}

// ---- finding what changed

static u64 stir(u64 hash, u64 value) {
    hash = (hash ^ value) * 0x9e3779b97f4a7c15ull;
    return hash ^ hash >> 32;
}

static u64 stir_pair(u64 hash, int a, int b) {
    return stir(hash, (u64)(u32)a << 32 | (u32)b);
}

static u64 stir_rect(u64 hash, Rect r) {
    return stir_pair(stir_pair(hash, r.x, r.y), r.w, r.h);
}

static u64 stir_float(u64 hash, float value) {
    u32 bits;
    memcpy(&bits, &value, sizeof bits);
    return stir(hash, bits);
}

// Shapes with the same hash look the same.
static u64 hash_shape(const Canvas *c, const Shape *shape) {
    u64 hash = stir_rect(stir(1, shape->kind), shape->area);
    switch (shape->kind) {
    case SHAPE_BOX: {
        const BoxPaint *paint = &shape->box.paint;
        hash = stir_rect(hash, shape->box.at);
        hash = stir(hash, (u64)paint->fill << 32 | paint->border);
        hash = stir(hash, (u64)paint->border_width);
        return stir_float(hash, paint->radius);
    }
    case SHAPE_SHADOW:
        hash = stir_rect(hash, shape->shadow.at);
        hash = stir_float(hash, shape->shadow.blur);
        return stir(hash, shape->shadow.color);
    case SHAPE_ICON:
        hash = stir_rect(hash, shape->icon.at);
        return stir(hash, (u64)shape->icon.icon << 32 | shape->icon.color);
    case SHAPE_TEXT:
        hash = stir(hash, shape->text.line->key + text_subpixel(c->text));
        hash = stir_pair(hash, shape->text.start, shape->text.end);
        hash = stir_float(hash, shape->text.x);
        return stir(hash, (u64)(u32)shape->text.baseline << 32 | shape->text.color);
    }
    return hash;
}

static void hash_tiles(Canvas *c) {
    memset(c->tiles, 0, (size_t)(c->columns * c->rows) * sizeof(u64));
    for (size_t i = 0; i < c->shape_count; i++) {
        Rect area = c->shapes[i].area;
        u64 hash = hash_shape(c, &c->shapes[i]);
        int last_row = (area.y + area.h - 1) / TILE, last_column = (area.x + area.w - 1) / TILE;
        for (int row = area.y / TILE; row <= last_row; row++) {
            for (int column = area.x / TILE; column <= last_column; column++) {
                u64 *tile = &c->tiles[row * c->columns + column];
                *tile = stir(*tile, hash);
            }
        }
    }
}

// Equal runs of tiles below each other become one rectangle.
static void add_changed(Canvas *c, size_t *count, Rect run) {
    for (size_t i = 0; i < *count; i++) {
        Rect *above = &c->changed[i];
        if (above->x != run.x || above->w != run.w || above->y + above->h != run.y) continue;
        above->h += run.h;
        return;
    }
    c->changed[(*count)++] = run;
}

static RectList find_changes(Canvas *c) {
    Rect picture = {0, 0, c->width, c->height};
    size_t count = 0;
    for (int row = 0; row < c->rows; row++) {
        const u64 *tiles = c->tiles + row * c->columns, *last = c->last_tiles + row * c->columns;
        for (int column = 0; column < c->columns; column++) {
            int start = column;
            while (column < c->columns && tiles[column] != last[column])
                column++;
            if (column == start) continue;
            Rect run = {start * TILE, row * TILE, (column - start) * TILE, TILE};
            add_changed(c, &count, rect_intersect(run, picture));
        }
    }
    return (RectList){c->changed, count};
}

// ---- painting

// Where nothing drawn before this shape can be seen: a rectangle inside its border and its round
// corners. Empty when the shape is not solid.
static Rect solid_part(const Shape *shape) {
    if (shape->kind != SHAPE_BOX || shape->box.paint.fill >> 24 != 255) return (Rect){0};
    Rect at = shape->box.at;
    int border = shape->box.paint.border_width;
    int round = MAX((int)ceilf(shape->box.paint.radius), border);
    Rect inside = at.w < at.h ? rect_inset(at, border, round) : rect_inset(at, round, border);
    return rect_intersect(inside, shape->area);
}

static void clear(Picture picture, Rect area) {
    for (int y = area.y; y < area.y + area.h; y++)
        memset(picture_row(picture, y) + area.x, 0, (size_t)area.w * sizeof(u32));
}

// Finds what hides a good part of `area`, from the shape `first` on.
static void find_covers(Canvas *c, size_t first, Rect area) {
    c->cover_count = 0;
    for (size_t i = first; i < c->shape_count && c->cover_count < MAX_COVERS; i++) {
        Rect solid = rect_intersect(solid_part(&c->shapes[i]), area);
        if (solid.w >= TILE && solid.h >= TILE) c->covers[c->cover_count++] = (Cover){i, solid};
    }
}

// Paints the part of a box in `area` that no later shape hides, going through the covers from
// `next` on. Most of a window is boxes on top of boxes, so this halves the pixels to write.
static void paint_box_around(Canvas *c, size_t box, size_t next, Picture picture, Rect area) {
    if (!area.w || !area.h) return;
    for (; next < c->cover_count; next++) {
        Rect hole = rect_intersect(area, c->covers[next].at);
        if (c->covers[next].shape <= box || !hole.w || !hole.h) continue;
        int right = hole.x + hole.w, bottom = hole.y + hole.h;
        const Rect around[] = {
            {area.x, area.y, area.w, hole.y - area.y},
            {area.x, hole.y, hole.x - area.x, hole.h},
            {right, hole.y, area.x + area.w - right, hole.h},
            {area.x, bottom, area.w, area.y + area.h - bottom},
        };
        for (size_t i = 0; i < COUNT(around); i++)
            paint_box_around(c, box, next + 1, picture, around[i]);
        return;
    }
    paint_box(&c->shapes[box].box, &c->corners, picture, area);
}

static void paint_shape(Canvas *c, size_t number, Picture picture, Rect area) {
    const Shape *shape = &c->shapes[number];
    switch (shape->kind) {
    case SHAPE_BOX: paint_box_around(c, number, 0, picture, area); break;
    case SHAPE_SHADOW: paint_shadow(&shape->shadow, picture, area); break;
    case SHAPE_ICON: paint_icon(&shape->icon, &c->icons, &c->contrasts, picture, area); break;
    case SHAPE_TEXT: paint_text(&shape->text, c->text, &c->contrasts, picture, area); break;
    }
}

static void paint_area(Canvas *c, Picture picture, Rect area) {
    size_t first = c->shape_count;
    while (first > 0 && !rect_covers(solid_part(&c->shapes[first - 1]), area))
        first--;
    if (first > 0)
        first--;
    else
        clear(picture, area);
    find_covers(c, first, area);
    for (size_t i = first; i < c->shape_count; i++) {
        Rect part = rect_intersect(c->shapes[i].area, area);
        if (part.w && part.h) paint_shape(c, i, picture, part);
    }
}

RectList canvas_finish(Canvas *c, Picture picture, bool everything) {
    if (!c->width || !c->height) return (RectList){0};
    hash_tiles(c);
    RectList changed;
    if (everything || c->resized) {
        c->changed[0] = (Rect){0, 0, c->width, c->height};
        changed = (RectList){c->changed, 1};
    } else {
        changed = find_changes(c);
    }
    c->resized = false;
    for (size_t i = 0; i < changed.count; i++)
        paint_area(c, picture, changed.at[i]);

    u64 *shown = c->tiles;
    c->tiles = c->last_tiles;
    c->last_tiles = shown;
    return changed;
}
