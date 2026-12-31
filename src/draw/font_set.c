// Which fonts there are and which one has a character.
#include "font_set.h"
#include "base/file.h"
#include "base/text.h"
#include "font/font_files.h"
#include <stdlib.h>
#include <string.h>

// File names without their extension, one for each weight. NULL: the regular one stands in, which
// may be a variable font that has all weights.
typedef struct {
    const char *files[WEIGHT_COUNT];
} Family;

// The main font is the first of these that the system has.
static const Family families[] = {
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

// A font for characters that the main one lacks.
typedef struct {
    const char *file;
    int number; // within a collection file
} Fallback;
typedef struct {
    const Fallback *at;
    size_t count;
} FallbackList;

// Tried in this order.
static const Fallback general_fallbacks[] = {
    {"segoeui", 0},
    {"seguisym", 0},
    {"NotoSans-Regular", 0},
    {"NotoSans[wght]", 0},
    {"DejaVuSans", 0},
    {"LiberationSans-Regular", 0},
    {"NotoSansSymbols2-Regular", 0},
    {"FreeSans", 0},
};
static const Fallback japanese_fonts[] = {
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
static const Fallback simplified_chinese_fonts[] = {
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
static const Fallback traditional_chinese_fonts[] = {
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
static const Fallback korean_fonts[] = {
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
static const FallbackList han_fonts[HAN_COUNT] = {
    [HAN_JAPANESE] = {japanese_fonts, COUNT(japanese_fonts)},
    [HAN_SIMPLIFIED] = {simplified_chinese_fonts, COUNT(simplified_chinese_fonts)},
    [HAN_TRADITIONAL] = {traditional_chinese_fonts, COUNT(traditional_chinese_fonts)},
    [HAN_KOREAN] = {korean_fonts, COUNT(korean_fonts)},
};

// ---- one face

static bool open_face(Face *face, const char *path, int number) {
    FontData data;
    if (!path || !font_file_map(path, &data)) return false;
    number = MIN(number, font_collection_size(data) - 1);
    *face = (Face){.path = path, .number = number};
    if (font_open(&face->font, data, number, NULL)) return true;
    font_file_unmap(data);
    return false;
}

static void close_face(Face *face) {
    font_file_unmap(face->font.data);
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

float face_advance(Face *face, u32 glyph) {
    if (!face->advances || glyph >= (u32)face->font.glyph_count)
        return font_advance(&face->font, glyph);
    float *known = &face->advances[glyph];
    if (*known < 0) *known = font_advance(&face->font, glyph);
    return *known;
}

// ---- the main font

static const char *find_file(const FontSet *set, const char *stem) {
    size_t length = stem ? strlen(stem) : 0;
    for (size_t i = 0; length && i < set->paths.len; i++) {
        const char *name = path_name(set->paths.at[i]);
        if (str_startsi(name, stem) && name[length] == '.' && !strchr(name + length + 1, '.'))
            return set->paths.at[i];
    }
    return NULL;
}

// Makes these files the main font, one for each weight. NULL: the regular one stands in.
static bool open_main_font(FontSet *set, const char *const paths[WEIGHT_COUNT]) {
    static const int weights[WEIGHT_COUNT] = {400, 500, 600};
    for (int w = 0; w < WEIGHT_COUNT; w++) {
        if (!open_face(&set->faces[w], paths[w] ? paths[w] : paths[WEIGHT_REGULAR], 0)) {
            while (w--)
                close_face(&set->faces[w]);
            return false;
        }
        set_face_weight(&set->faces[w], weights[w]);
    }
    return true;
}

static bool open_family(FontSet *set, const Family *family) {
    const char *paths[WEIGHT_COUNT];
    for (int w = 0; w < WEIGHT_COUNT; w++)
        paths[w] = find_file(set, family->files[w]);
    return open_main_font(set, paths);
}

static bool can_be_main_font(const char *path, bool allow_monospace) {
    Face face;
    if (!open_face(&face, path, 0)) return false;
    const Font *f = &face.font;
    bool has_letters = font_glyph(f, 'A') && font_glyph(f, 'z') && font_glyph(f, '0');
    bool usable = has_letters && !f->italic && (allow_monospace || !f->monospace);
    close_face(&face);
    return usable;
}

// Last resort on an unusual system: any upright font with the letters of the alphabet.
static bool open_any_font(FontSet *set, bool allow_monospace) {
    for (size_t i = 0; i < set->paths.len; i++) {
        const char *paths[WEIGHT_COUNT] = {set->paths.at[i]};
        if (can_be_main_font(paths[0], allow_monospace) && open_main_font(set, paths)) return true;
    }
    return false;
}

bool font_set_open(FontSet *set, Err *err) {
    *set = (FontSet){.han = HAN_SIMPLIFIED};
    set->paths.arena = &set->arena;
    font_files(&set->arena, &set->paths);
    bool found = false;
    for (size_t i = 0; i < COUNT(families) && !found; i++)
        found = open_family(set, &families[i]);
    if (!found && !open_any_font(set, false) && !open_any_font(set, true))
        return fail(err, "no font found on this system");
    set->count = WEIGHT_COUNT;
    return true;
}

void font_set_close(FontSet *set) {
    for (int i = 0; i < set->count; i++)
        close_face(&set->faces[i]);
    arena_release(&set->arena);
}

// ---- other fonts

static int add_face(FontSet *set, const char *path, int number) {
    for (int i = WEIGHT_COUNT; i < set->count; i++)
        if (set->faces[i].path == path && set->faces[i].number == number) return i;
    if (set->count == MAX_FACES) return -1;
    return open_face(&set->faces[set->count], path, number) ? set->count++ : -1;
}

// Opens the listed fonts one after the other until one has the character.
static int search_list(FontSet *set, FallbackList list, u32 codepoint) {
    for (size_t i = 0; i < list.count; i++) {
        const char *path = find_file(set, list.at[i].file);
        int face = path ? add_face(set, path, list.at[i].number) : -1;
        if (face >= 0 && font_glyph(&set->faces[face].font, codepoint)) return face;
    }
    return -1;
}

static int search_everything(FontSet *set, u32 codepoint) {
    for (size_t i = 0; i < set->paths.len; i++) {
        Face face;
        if (!open_face(&face, set->paths.at[i], 0)) continue;
        bool usable = !face.font.italic && font_glyph(&face.font, codepoint);
        close_face(&face);
        if (usable) return add_face(set, set->paths.at[i], 0);
    }
    return -1;
}

bool is_east_asian(u32 codepoint) {
    static const u32 ranges[][2] = {
        {0x1100, 0x11ff}, {0x2e80, 0xd7ff}, {0xf900, 0xfaff}, {0xff00, 0xffef}, {0x20000, 0x3ffff}};
    for (size_t i = 0; i < COUNT(ranges); i++)
        if (codepoint >= ranges[i][0] && codepoint <= ranges[i][1]) return true;
    return false;
}

// Syllables that only one language has say which fonts fit best.
static HanStyle best_style(const FontSet *set, u32 codepoint) {
    if (codepoint >= 0xac00 && codepoint <= 0xd7af) return HAN_KOREAN;
    if (codepoint >= 0x3040 && codepoint <= 0x30ff) return HAN_JAPANESE;
    return set->han;
}

static int search_fallbacks(FontSet *set, u32 codepoint) {
    if (is_east_asian(codepoint)) {
        HanStyle best = best_style(set, codepoint);
        for (int i = 0; i < HAN_COUNT; i++) {
            int face = search_list(set, han_fonts[(best + i) % HAN_COUNT], codepoint);
            if (face >= 0) return face;
        }
    }
    const FallbackList general = {general_fallbacks, COUNT(general_fallbacks)};
    int face = search_list(set, general, codepoint);
    return face >= 0 ? face : search_everything(set, codepoint);
}

int font_set_choose(FontSet *set, u32 codepoint, Weight weight) {
    if (font_glyph(&set->faces[weight].font, codepoint)) return weight;
    for (size_t i = 0; i < set->missing_count; i++)
        if (set->missing[i] == codepoint) return weight;
    int face = search_fallbacks(set, codepoint);
    if (face >= 0) return face;
    if (set->missing_count == COUNT(set->missing)) set->missing_count = 0;
    set->missing[set->missing_count++] = codepoint;
    return weight;
}
