#include "text.h"
#include "font.h"
#include "path.h"
#include "base/file.h"
#include "base/text.h"
#include "base/utf8.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---- which fonts

// File names without their extension. One variable font may stand for all three weights.
typedef struct {
    const char *files[WEIGHT_COUNT];
} Family;

static const Family FAMILIES[] = {
#ifdef _WIN32
    {{"segoeui", "seguisb", "seguisb"}},
    {{"segoeui", "segoeuib", "segoeuib"}},
    {{"tahoma", "tahomabd", "tahomabd"}},
    {{"arial", "arialbd", "arialbd"}},
#endif
    {{"Inter-Regular", "Inter-Medium", "Inter-SemiBold"}},
    {{"InterVariable"}},
    {{"Inter[opsz,wght]"}},
    {{"Inter[slnt,wght]"}},
    {{"AdwaitaSans-Regular"}},
    {{"NotoSans-Regular", "NotoSans-Medium", "NotoSans-SemiBold"}},
    {{"NotoSans[wght]"}},
    {{"NotoSans[wdth,wght]"}},
    {{"NotoSans-VF"}},
    {{"NotoSans-Regular", NULL, "NotoSans-Bold"}},
    {{"Cantarell-Regular", NULL, "Cantarell-Bold"}},
    {{"Ubuntu[wdth,wght]"}},
    {{"Ubuntu-R", "Ubuntu-M", "Ubuntu-B"}},
    {{"Roboto-Regular", "Roboto-Medium", "Roboto-Bold"}},
    {{"OpenSans-Regular", NULL, "OpenSans-SemiBold"}},
    {{"OpenSans[wdth,wght]"}},
    {{"SourceSans3-Regular", NULL, "SourceSans3-Semibold"}},
    {{"DejaVuSans", NULL, "DejaVuSans-Bold"}},
    {{"LiberationSans-Regular", NULL, "LiberationSans-Bold"}},
    {{"FreeSans", NULL, "FreeSansBold"}},
};

// Fonts for characters that the main one lacks, tried in this order. `font` is the number within a
// collection file.
typedef struct {
    const char *file;
    int font;
} Fallback;

static const Fallback GENERAL_FALLBACKS[] = {
    {"segoeui", 0},
    {"seguisym", 0},
    {"NotoSans-Regular", 0},
    {"NotoSans[wght]", 0},
    {"DejaVuSans", 0},
    {"LiberationSans-Regular", 0},
    {"NotoSansSymbols2-Regular", 0},
    {"FreeSans", 0},
};
static const Fallback JAPANESE[] = {
    {"YuGothR", 1},
    {"YuGothM", 1},
    {"meiryo", 2},
    {"NotoSansCJK-Regular", 0},
    {"NotoSansCJKjp-Regular", 0},
    {"NotoSansJP-Regular", 0},
    {"SourceHanSans-Regular", 0},
    {"SourceHanSansJP-Regular", 0},
    {"ipagp", 0},
    {"ipag", 0},
    {"TakaoPGothic", 0},
    {"VL-Gothic-Regular", 0},
    {"msgothic", 1},
};
static const Fallback SIMPLIFIED_CHINESE[] = {
    {"msyh", 1},
    {"NotoSansCJK-Regular", 2},
    {"NotoSansCJKsc-Regular", 0},
    {"NotoSansSC-Regular", 0},
    {"SourceHanSans-Regular", 2},
    {"SourceHanSansSC-Regular", 0},
    {"SourceHanSansCN-Regular", 0},
    {"wqy-microhei", 0},
    {"wqy-zenhei", 0},
    {"DroidSansFallbackFull", 0},
    {"DroidSansFallback", 0},
    {"simsun", 0},
};
static const Fallback TRADITIONAL_CHINESE[] = {
    {"msjh", 1},
    {"NotoSansCJK-Regular", 3},
    {"NotoSansCJKtc-Regular", 0},
    {"NotoSansTC-Regular", 0},
    {"SourceHanSans-Regular", 3},
    {"SourceHanSansTC-Regular", 0},
    {"SourceHanSansTW-Regular", 0},
    {"uming", 1},
    {"mingliu", 1},
};
static const Fallback KOREAN[] = {
    {"malgun", 0},
    {"NotoSansCJK-Regular", 1},
    {"NotoSansCJKkr-Regular", 0},
    {"NotoSansKR-Regular", 0},
    {"SourceHanSans-Regular", 1},
    {"SourceHanSansKR-Regular", 0},
    {"NanumGothic", 0},
    {"UnDotum", 0},
    {"gulim", 1},
};
enum { SCRIPT_JAPANESE, SCRIPT_SIMPLIFIED, SCRIPT_TRADITIONAL, SCRIPT_KOREAN, SCRIPT_COUNT };
static const struct {
    const Fallback *fonts;
    size_t count;
} EAST_ASIAN[SCRIPT_COUNT] = {
    [SCRIPT_JAPANESE] = {JAPANESE, COUNT(JAPANESE)},
    [SCRIPT_SIMPLIFIED] = {SIMPLIFIED_CHINESE, COUNT(SIMPLIFIED_CHINESE)},
    [SCRIPT_TRADITIONAL] = {TRADITIONAL_CHINESE, COUNT(TRADITIONAL_CHINESE)},
    [SCRIPT_KOREAN] = {KOREAN, COUNT(KOREAN)},
};

#define MAX_FACES 32

typedef struct {
    Font font;
    const char *path;
    int number;      // within a collection
    float *advances; // variable fonts: known widths, or -1. Working them out takes a while
} Face;

static Arena paths_arena;
static StrList paths;         // every font file on the system
static Face faces[MAX_FACES]; // the first WEIGHT_COUNT are the main font
static int face_count;
static u32 missing[64]; // characters that no font has, so that the search is not repeated
static size_t missing_count;
static Language language;
static bool subpixel;

static bool has_stem(const char *path, const char *stem) {
    const char *name = path_name(path);
    size_t n = strlen(stem);
    return str_startsi(name, stem) && name[n] == '.' && !strchr(name + n + 1, '.');
}
static const char *find_file(const char *stem) {
    for (size_t i = 0; stem && i < paths.len; i++)
        if (has_stem(paths.at[i], stem)) return paths.at[i];
    return NULL;
}

static bool open_face(Face *face, const char *path, int number) {
    FontData data;
    if (!path || !font_map(path, &data)) return false;
    number = MIN(number, font_collection_size(data) - 1);
    *face = (Face){.path = path, .number = number};
    if (font_open(&face->font, data, number, NULL)) return true;
    font_unmap(data);
    return false;
}
static void close_face(Face *face) {
    font_unmap(face->font.data);
    free(face->advances);
    *face = (Face){0};
}

static void set_face_weight(Face *face, int weight) {
    font_set_weight(&face->font, weight);
    if (face->font.weight_position == 0) return;
    face->advances = malloc(sizeof(float) * (size_t)face->font.glyph_count);
    for (int i = 0; face->advances && i < face->font.glyph_count; i++)
        face->advances[i] = -1;
}

// Makes these files the main font, one for each weight. NULL: the regular one stands in.
static bool open_main_font(const char *const files[WEIGHT_COUNT]) {
    static const int weights[WEIGHT_COUNT] = {400, 500, 600};
    for (int w = 0; w < WEIGHT_COUNT; w++) {
        if (!open_face(&faces[w], files[w] ? files[w] : files[WEIGHT_REGULAR], 0)) {
            while (w--)
                close_face(&faces[w]);
            return false;
        }
        set_face_weight(&faces[w], weights[w]);
    }
    return true;
}

static bool open_family(const Family *family) {
    const char *files[WEIGHT_COUNT];
    for (int w = 0; w < WEIGHT_COUNT; w++)
        files[w] = find_file(family->files[w]);
    return open_main_font(files);
}

// Last resort on an unusual system: any upright font with the letters of the alphabet.
static bool open_any_family(bool monospace) {
    for (size_t i = 0; i < paths.len; i++) {
        Face face;
        if (!open_face(&face, paths.at[i], 0)) continue;
        const Font *f = &face.font;
        bool usable = !f->italic && (monospace || !f->monospace) && font_glyph(f, 'A')
                      && font_glyph(f, 'z') && font_glyph(f, '0');
        close_face(&face);
        if (usable && open_main_font((const char *[WEIGHT_COUNT]){paths.at[i]})) return true;
    }
    return false;
}

bool text_start(Err *err) {
    paths = (StrList){.arena = &paths_arena};
    font_files(&paths_arena, &paths);
    bool found = false;
    for (size_t i = 0; i < COUNT(FAMILIES) && !found; i++)
        found = open_family(&FAMILIES[i]);
    if (!found && !open_any_family(false) && !open_any_family(true))
        return fail(err, "no font found on this system");
    face_count = WEIGHT_COUNT;
    return true;
}

static int add_face(const char *path, int number) {
    for (int i = WEIGHT_COUNT; i < face_count; i++) {
        if (faces[i].path == path && faces[i].number == number) return i;
    }
    if (face_count == MAX_FACES || !open_face(&faces[face_count], path, number)) return -1;
    return face_count++;
}

// Opens the listed fonts one after the other until one has the character.
static int search_fallbacks(const Fallback *list, size_t count, u32 c) {
    for (size_t i = 0; i < count; i++) {
        const char *path = find_file(list[i].file);
        int face = path ? add_face(path, list[i].font) : -1;
        if (face >= 0 && font_glyph(&faces[face].font, c)) return face;
    }
    return -1;
}
static int search_everything(u32 c) {
    for (size_t i = 0; i < paths.len; i++) {
        Face face;
        if (!open_face(&face, paths.at[i], 0)) continue;
        bool usable = !face.font.italic && font_glyph(&face.font, c);
        close_face(&face);
        if (usable) return add_face(paths.at[i], 0);
    }
    return -1;
}

static bool is_east_asian(u32 c) {
    static const u32 ranges[][2] = {
        {0x1100, 0x11ff}, {0x2e80, 0xd7ff}, {0xf900, 0xfaff}, {0xff00, 0xffef}, {0x20000, 0x3ffff}};
    for (size_t i = 0; i < COUNT(ranges); i++)
        if (c >= ranges[i][0] && c <= ranges[i][1]) return true;
    return false;
}

// Chinese and Japanese share characters but draw some of them differently, so the app's language
// goes first.
static int preferred_script(u32 c) {
    if (c >= 0xac00 && c <= 0xd7af) return SCRIPT_KOREAN;
    if (c >= 0x3040 && c <= 0x30ff) return SCRIPT_JAPANESE;
    switch (language) {
    case LANGUAGE_JA: return SCRIPT_JAPANESE;
    case LANGUAGE_ZH_TW: return SCRIPT_TRADITIONAL;
    case LANGUAGE_KO: return SCRIPT_KOREAN;
    default: return SCRIPT_SIMPLIFIED;
    }
}

static int find_fallback(u32 c) {
    if (is_east_asian(c)) {
        int first = preferred_script(c);
        for (int i = 0; i < SCRIPT_COUNT; i++) {
            int script = (first + i) % SCRIPT_COUNT,
                face = search_fallbacks(EAST_ASIAN[script].fonts, EAST_ASIAN[script].count, c);
            if (face >= 0) return face;
        }
    }
    int face = search_fallbacks(GENERAL_FALLBACKS, COUNT(GENERAL_FALLBACKS), c);
    return face >= 0 ? face : search_everything(c);
}

// The font to take this character from. The main one also stands in for characters nobody has, and
// shows its empty box.
static int choose_face(u32 c, Weight weight) {
    if (font_glyph(&faces[weight].font, c)) return weight;
    for (size_t i = 0; i < missing_count; i++)
        if (missing[i] == c) return weight;
    int face = find_fallback(c);
    if (face >= 0) return face;
    if (missing_count == COUNT(missing)) missing_count = 0;
    missing[missing_count++] = c;
    return weight;
}

// ---- shaping

// Lines are kept from one frame to the next: a frame looks here first, then takes over what the
// frame before had, and only then shapes the text. What was used in neither frame is gone with its
// arena.
typedef struct {
    Arena arena;
    TextLine *slots[1024];
    int count;
} LineTable;
static LineTable tables[2];
static int current;

static u64 hash_bytes(u64 h, const void *data, size_t n) {
    const u8 *p = data;
    for (; n >= 8; n -= 8, p += 8) {
        u64 word;
        memcpy(&word, p, 8);
        h = (h ^ word) * 0x9e3779b97f4a7c15ull;
        h ^= h >> 32;
    }
    for (; n; n--)
        h = (h ^ *p++) * 0x100000001b3ull;
    return h ^ h >> 29;
}

static TextLine **find_slot(LineTable *t, u64 key) {
    size_t i = key % COUNT(t->slots);
    while (t->slots[i] && t->slots[i]->key != key)
        i = (i + 1) % COUNT(t->slots);
    return &t->slots[i];
}

static float glyph_advance(Face *face, u32 glyph) {
    if (!face->advances || glyph >= (u32)face->font.glyph_count)
        return font_advance(&face->font, glyph);
    float *known = &face->advances[glyph];
    if (*known < 0) *known = font_advance(&face->font, glyph);
    return *known;
}

static bool may_not_start_line(u32 c) {
    return c == 0x3001 || c == 0x3002 || c == 0xff0c || c == 0xff0e || c == 0xff01 || c == 0xff1f
           || c == 0xff09 || c == 0x300d || c == 0x30fc || c == 0x30fb;
}
static bool ends_word(u32 c, u32 next) {
    if (!next || is_space((int)next)) return false; // the break belongs after the space
    if (c == '-' || c == 0x2013) return next > '9' || next < '0';
    return is_space((int)c) || c == 0x2014
           || ((is_east_asian(c) || is_east_asian(next)) && !may_not_start_line(next));
}

static void shape(TextLine *t, const char *s, Weight weight, Glyph *out) {
    const char *p = s;
    float x = 0;
    int count = 0, last_face = -1;
    u32 last_glyph = 0;
    for (u32 c = utf8_next(&p), next, at = 0; c; c = next) {
        u32 next_at = (u32)(p - s);
        next = utf8_next(&p);
        if (c < ' ') c = ' ';
        int index = choose_face(c, weight);
        Face *face = &faces[index];
        u32 glyph = font_glyph(&face->font, c);
        float scale = t->size / (float)face->font.units_per_em;
        if (index == last_face) x += font_kerning(&face->font, last_glyph, glyph) * scale;
        out[count++] = (Glyph){.glyph = (u16)glyph,
                               .face = (u8)index,
                               .space = is_space((int)c),
                               .wrap_after = ends_word(c, next),
                               .x = x,
                               .byte = at};
        x += glyph_advance(face, glyph) * scale;
        last_face = index;
        last_glyph = glyph;
        at = next_at;
    }
    t->glyphs = out;
    t->count = count;
    t->width = x;
}

const TextLine *text_shape(const char *s, Weight weight, float pixel_size) {
    struct {
        float size;
        u32 weight, language;
    } style = {pixel_size, (u32)weight, (u32)language};
    size_t bytes = strlen(s);
    u64 key = hash_bytes(hash_bytes(0xcbf29ce484222325ull, &style, sizeof style), s, bytes);
    LineTable *now = &tables[current];
    TextLine **slot = find_slot(now, key);
    if (*slot) return *slot;
    const TextLine *before = *find_slot(&tables[!current], key);
    size_t room = before ? (size_t)before->count
                         : bytes; // bad UTF-8 makes a character of each byte
    TextLine *t = NEW(&now->arena, TextLine);
    Glyph *glyphs = NEW_ARRAY(&now->arena, Glyph, room);
    if (before) {
        *t = *before;
        if (room) memcpy(glyphs, before->glyphs, sizeof(Glyph) * room);
        t->glyphs = glyphs;
    } else {
        *t = (TextLine){.key = key, .bytes = (u32)bytes, .size = pixel_size};
        shape(t, s, weight, glyphs);
    }
    if (now->count
        < (int)COUNT(now->slots) * 3
              / 4) { // beyond that, far more text than any page has, lines are not shared
        now->count++;
        *slot = t;
    }
    return t;
}

static void clear_table(LineTable *t) {
    arena_reset(&t->arena);
    memset(t->slots, 0, sizeof t->slots);
    t->count = 0;
}
void text_end_frame(void) {
    current = !current;
    clear_table(&tables[current]);
}

void text_set_language(Language l) {
    language = l;
} // part of every line's key, so old lines stay valid for this frame

// ---- measuring

static float round_down_half(float x) {
    return ceilf(x - 0.5f);
} // 2.5 becomes 2

int text_height(float point_size, float scale) {
    const float golden_ratio = 1.618034f;
    return (int)round_down_half(roundf(point_size * golden_ratio) * scale);
}
int text_baseline(float pixel_size, int line_height) {
    const Font *f = &faces[WEIGHT_REGULAR].font;
    float scale = pixel_size / (float)f->units_per_em, ascent = (float)f->ascent * scale,
          descent = -(float)f->descent * scale;
    return (int)round_down_half(((float)line_height - ascent - descent) / 2 + ascent);
}

float text_caret_x(const TextLine *t, u32 byte) {
    for (int i = 0; i < t->count; i++)
        if (t->glyphs[i].byte >= byte) return t->glyphs[i].x;
    return t->width;
}
u32 text_byte_at(const TextLine *t, float x) {
    for (int i = 0; i < t->count; i++) {
        float end = i + 1 < t->count ? t->glyphs[i + 1].x : t->width;
        if (x < 0.5f * (t->glyphs[i].x + end)) return t->glyphs[i].byte;
    }
    return t->bytes;
}

static float piece_width(const TextLine *t, int start, int end) {
    return (end < t->count ? t->glyphs[end].x : t->width)
           - (start < t->count ? t->glyphs[start].x : t->width);
}
static int skip_spaces_back(const TextLine *t, int start, int end) {
    while (end > start && t->glyphs[end - 1].space)
        end--;
    return end;
}

TextPiece text_wrap(const TextLine *t, int start, float width) {
    const float rounding = 0.01f;
    int next = t->count, last_break = -1;
    for (int i = start; i < t->count; i++) {
        if (!t->glyphs[i].space && piece_width(t, start, i + 1) > width + rounding) {
            next = last_break > start ? last_break
                                      : MAX(i, start + 1); // a word longer than the line is cut
            break;
        }
        if (t->glyphs[i].wrap_after) last_break = i + 1;
    }
    int end = next < t->count ? skip_spaces_back(t, start, next) : next;
    return (TextPiece){start, end, next, piece_width(t, start, end)};
}

// ---- glyph pictures

#define GLYPH_SLOTS 4096 // 2 to the power of 12: a key's hash has 12 bits
#define GLYPH_BYTES_LIMIT (4 << 20)
#define MAX_GLYPH_PIXELS 512

typedef struct {
    u64 key;
    GlyphImage image;
} GlyphSlot; // key 0: free
static GlyphSlot glyph_slots[GLYPH_SLOTS];
static Arena glyph_arena;
static size_t glyph_count, glyph_bytes;

static void forget_glyphs(void) {
    memset(glyph_slots, 0, sizeof glyph_slots);
    arena_reset(&glyph_arena);
    glyph_count = glyph_bytes = 0;
}
void text_set_subpixel(bool on) {
    if (on != subpixel) forget_glyphs();
    subpixel = on;
}
bool text_subpixel(void) {
    return subpixel;
}

// Light hinting: moves the baseline, the top of the small letters and the top of the capitals onto
// whole pixels and stretches what lies between. Round letters reach a little past those lines,
// which small sizes cannot show, so their edge counts as the line.
typedef struct {
    float from[3], to[3];
    int count;
} Snap;

// Small letters become easier to read when their height is rounded up rather than down. This is the
// usual rule for CFF fonts below 40 pixels. TrueType fonts are drawn for plain rounding.
static float whole_height(const Font *f, i32 units, float scale) {
    float boost = f->cff.length ? CLAMP(0.6f - 0.015f * scale * (float)f->units_per_em, 0, 0.49f)
                                : 0;
    return MAX(roundf((float)units * scale + boost), 1);
}

static Snap snap_heights(const Font *f, FontBox box, float scale) {
    Snap s = {{0}, {0}, 0};
    float past = 0.025f * (float)f->units_per_em, x_height = (float)f->x_height,
          cap_height = (float)f->cap_height;
    bool round_bottom = box.y0 < 0 && box.y0 > -past;
    s.from[s.count++] = round_bottom ? box.y0 * scale : 0;
    bool small = box.y1 >= x_height - 1 && box.y1 < x_height + past,
         capital = box.y1 >= cap_height - 1 && box.y1 < cap_height + past;
    if (small || !capital) {
        s.to[s.count] = whole_height(f, f->x_height, scale);
        s.from[s.count++] = (small ? box.y1 : x_height) * scale;
    }
    if (capital) {
        s.to[s.count] = whole_height(f, f->cap_height, scale);
        s.from[s.count++] = box.y1 * scale;
    }
    return s;
}
static float snapped(const Snap *s, float y) {
    if (y <= s->from[0]) return y - s->from[0] + s->to[0];
    for (int i = 1; i < s->count; i++) {
        if (y <= s->from[i])
            return s->to[i - 1]
                   + (y - s->from[i - 1]) * (s->to[i] - s->to[i - 1])
                         / (s->from[i] - s->from[i - 1]);
    }
    return y - s->from[s->count - 1] + s->to[s->count - 1];
}

// Turns three samples per pixel into red, green and blue, each softened with its neighbours so that
// the colours stay faint.
static void filter_subpixels(const u8 *wide, int width, int height, u8 *out) {
    static const int weight[5] = {8, 77, 86, 77, 8};
    for (int y = 0; y < height; y++, wide += 3 * width) {
        for (int x = 0; x < 3 * width; x++) {
            int sum = 0;
            for (int i = 0; i < 5; i++) {
                int from = x + i - 2;
                if (from >= 0 && from < 3 * width) sum += weight[i] * wide[from];
            }
            *out++ = (u8)(sum >> 8);
        }
    }
}

// Where a glyph goes on its picture: scaled, snapped and moved, with `across` samples for each
// pixel of the width.
typedef struct {
    float scale, shift, left, top;
    int across;
    Snap snap;
} Placement;

static void trace_outline(Raster *r, const Outline *o, const Placement *to) {
    for (int i = 0; i < o->count; i++) {
        const Segment *s = &o->at[i];
        float x[3], y[3];
        for (int p = 0; p < 3; p++) {
            x[p] = (s->x[p] * to->scale + to->shift - to->left) * (float)to->across;
            y[p] = to->top - snapped(&to->snap, s->y[p] * to->scale);
        }
        switch (s->kind) {
        case SEGMENT_MOVE: raster_move(r, x[0], y[0]); break;
        case SEGMENT_LINE: raster_line(r, x[0], y[0]); break;
        case SEGMENT_QUAD: raster_quad(r, x[0], y[0], x[1], y[1]); break;
        case SEGMENT_CUBIC: raster_cubic(r, x[0], y[0], x[1], y[1], x[2], y[2]); break;
        }
    }
}

static GlyphImage draw_glyph(const Font *f, u32 glyph, float pixel_size, int quarter,
                             Arena *scratch) {
    GlyphImage image = {.subpixel = subpixel};
    Outline o;
    if (!font_outline(f, glyph, scratch, &o)) return image;
    float scale = pixel_size / (float)f->units_per_em, shift = 0.25f * (float)quarter;
    FontBox box = outline_box(&o);
    Snap snap = snap_heights(f, box, scale);
    int margin = subpixel ? 1 : 0; // the filter spreads into the next pixel
    float left = floorf(box.x0 * scale + shift) - (float)margin,
          right = ceilf(box.x1 * scale + shift) + (float)margin;
    float top = ceilf(snapped(&snap, box.y1 * scale)),
          bottom = floorf(snapped(&snap, box.y0 * scale));
    if (!(right > left && top > bottom && right - left <= MAX_GLYPH_PIXELS
          && top - bottom <= MAX_GLYPH_PIXELS))
        return image;
    if (fabsf(left) > 4 * MAX_GLYPH_PIXELS || fabsf(top) > 4 * MAX_GLYPH_PIXELS) return image;

    int width = (int)(right - left), height = (int)(top - bottom), across = subpixel ? 3 : 1;
    Raster r;
    raster_start(&r, scratch, width * across, height);
    trace_outline(&r, &o, &(Placement){scale, shift, left, top, across, snap});
    size_t bytes = (size_t)width * (size_t)height * (size_t)across;
    u8 *mask = arena_alloc(&glyph_arena, bytes);
    glyph_bytes += bytes;
    if (subpixel) {
        u8 *wide = arena_alloc(scratch, bytes);
        raster_finish(&r, FILL_NONZERO, wide);
        filter_subpixels(wide, width, height, mask);
    } else {
        raster_finish(&r, FILL_NONZERO, mask);
    }
    image.mask = mask;
    image.left = (i16)left;
    image.top = (i16)-top;
    image.width = (i16)width;
    image.height = (i16)height;
    return image;
}

static GlyphSlot *find_glyph_slot(u64 key) {
    size_t i = (key * 0x9e3779b97f4a7c15ull) >> 52;
    while (glyph_slots[i].key && glyph_slots[i].key != key)
        i = (i + 1) % GLYPH_SLOTS;
    return &glyph_slots[i];
}

GlyphImage glyph_image(const Glyph *g, float pixel_size, int quarter) {
    u32 size_bits;
    memcpy(&size_bits, &pixel_size, 4);
    u64 key = 1ull << 63 | (u64)size_bits << 27 | (u64)g->face << 19 | (u64)(quarter & 3) << 17
              | (u64)g->glyph;
    GlyphSlot *slot = find_glyph_slot(key);
    if (slot->key) return slot->image;
    if (glyph_count >= GLYPH_SLOTS * 3 / 4 || glyph_bytes > GLYPH_BYTES_LIMIT) {
        forget_glyphs();
        slot = find_glyph_slot(key);
    }
    static Arena scratch;
    *slot = (GlyphSlot){key,
                        draw_glyph(&faces[g->face].font, g->glyph, pixel_size, quarter, &scratch)};
    arena_reset(&scratch);
    glyph_count++;
    return slot->image;
}

void text_stop(void) {
    for (int i = 0; i < face_count; i++)
        close_face(&faces[i]);
    face_count = 0;
    missing_count = 0;
    for (int i = 0; i < 2; i++) {
        clear_table(&tables[i]);
        arena_release(&tables[i].arena);
    }
    forget_glyphs();
    arena_release(&glyph_arena);
    arena_release(&paths_arena);
}
