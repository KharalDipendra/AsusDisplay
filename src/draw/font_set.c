// Which fonts there are and which one has a character.
#include "font_set.h"
#include "base/clock.h"
#include "base/file.h"
#include "base/text.h"
#include "font/font_files.h"
#include <string.h>

// ---- the names of the usual fonts

// File names without their extension. They are plain text because pointers to each of them would
// take more room than the names.

// The main font is the first of these that the system has: a line for each, with its files for the
// weights. "-" or nothing: the regular one stands in, which may be a variable font that has all
// weights.
static const char FAMILIES[] =
#ifdef _WIN32
    "segoeui seguisb seguisb\n"
    "segoeui segoeuib segoeuib\n"
    "tahoma tahomabd tahomabd\n"
    "arial arialbd arialbd\n"
#endif
    "Inter-Regular Inter-Medium Inter-SemiBold\n"
    "InterVariable\n"
    "Inter[opsz,wght]\n"
    "Inter[slnt,wght]\n"
    "AdwaitaSans-Regular\n"
    "NotoSans-Regular NotoSans-Medium NotoSans-SemiBold\n"
    "NotoSans[wght]\n"
    "NotoSans[wdth,wght]\n"
    "NotoSans-VF\n"
    "NotoSans-Regular - NotoSans-Bold\n"
    "Cantarell-Regular - Cantarell-Bold\n"
    "Ubuntu[wdth,wght]\n"
    "Ubuntu-R Ubuntu-M Ubuntu-B\n"
    "Roboto-Regular Roboto-Medium Roboto-Bold\n"
    "OpenSans-Regular - OpenSans-SemiBold\n"
    "OpenSans[wdth,wght]\n"
    "SourceSans3-Regular - SourceSans3-Semibold\n"
    "DejaVuSans - DejaVuSans-Bold\n"
    "LiberationSans-Regular - LiberationSans-Bold\n"
    "FreeSans - FreeSansBold\n";

// Fonts for characters that the main one lacks, tried in this order. The number is the font's place
// within a collection file, if that isn't the first.
static const char GENERAL_FONTS[] =
    "segoeui seguisym NotoSans-Regular NotoSans[wght] DejaVuSans LiberationSans-Regular "
    "NotoSansSymbols2-Regular FreeSans";
static const char *const HAN_FONTS[HAN_COUNT] = {
    [HAN_JAPANESE] =
        "YuGothR:1 YuGothM:1 meiryo:2 NotoSansCJK-Regular NotoSansCJKjp-Regular NotoSansJP-Regular "
        "SourceHanSans-Regular SourceHanSansJP-Regular ipagp ipag TakaoPGothic VL-Gothic-Regular "
        "msgothic:1",
    [HAN_SIMPLIFIED] =
        "msyh:1 NotoSansCJK-Regular:2 NotoSansCJKsc-Regular NotoSansSC-Regular "
        "SourceHanSans-Regular:2 SourceHanSansSC-Regular SourceHanSansCN-Regular wqy-microhei "
        "wqy-zenhei DroidSansFallbackFull DroidSansFallback simsun",
    [HAN_TRADITIONAL] =
        "msjh:1 NotoSansCJK-Regular:3 NotoSansCJKtc-Regular NotoSansTC-Regular "
        "SourceHanSans-Regular:3 SourceHanSansTC-Regular SourceHanSansTW-Regular uming:1 mingliu:1",
    [HAN_KOREAN] = "malgun NotoSansCJK-Regular:1 NotoSansCJKkr-Regular NotoSansKR-Regular "
                   "SourceHanSans-Regular:1 SourceHanSansKR-Regular NanumGothic UnDotum gulim:1",
};

// Copies the next name of a line. Returns false at the end of the line.
static bool next_name(const char **p, char name[64]) {
    *p += strspn(*p, " ");
    size_t length = strcspn(*p, " \n");
    memcpy(name, *p, length);
    name[length] = 0;
    *p += length;
    return length > 0;
}

static const char *find_file(const FontSet *set, const char *stem) {
    size_t length = strlen(stem);
    for (size_t i = 0; length && i < set->paths.len; i++) {
        const char *name = path_name(set->paths.at[i]);
        if (str_startsi(name, stem) && name[length] == '.' && !strchr(name + length + 1, '.'))
            return set->paths.at[i];
    }
    return NULL;
}

// ---- the main font

// Makes these files the main font, one for each weight. NULL: the regular one stands in.
static bool open_main_font(FontSet *set, const char *const paths[WEIGHT_COUNT]) {
    static const int WEIGHTS[WEIGHT_COUNT] = {400, 500, 600};
    for (int w = 0; w < WEIGHT_COUNT; w++) {
        if (!face_open(&set->faces[w], paths[w] ? paths[w] : paths[WEIGHT_REGULAR], 0)) {
            while (w--)
                face_close(&set->faces[w]);
            return false;
        }
        face_set_weight(&set->faces[w], WEIGHTS[w]);
    }
    return true;
}

static bool open_family(FontSet *set, const char *line) {
    char name[64];
    const char *paths[WEIGHT_COUNT] = {0};
    for (int w = 0; w < WEIGHT_COUNT && next_name(&line, name); w++)
        paths[w] = find_file(set, name);
    return open_main_font(set, paths);
}

static bool open_usual_font(FontSet *set) {
    for (const char *line = FAMILIES; *line; line = strchr(line, '\n') + 1)
        if (open_family(set, line)) return true;
    return false;
}

static bool can_be_main_font(const char *path, bool allow_monospace) {
    Face face;
    if (!face_open(&face, path, 0)) return false;
    const Font *f = &face.font;
    bool has_letters = font_glyph(f, 'A') && font_glyph(f, 'z') && font_glyph(f, '0');
    bool usable = has_letters && !f->italic && (allow_monospace || !f->monospace);
    face_close(&face);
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
    set->han = HAN_SIMPLIFIED;
    set->paths.arena = &set->arena;
    font_files(&set->arena, &set->paths);
    if (!open_usual_font(set) && !open_any_font(set, false) && !open_any_font(set, true))
        return fail(err, "no font found on this system");
    set->count = WEIGHT_COUNT;
    return true;
}

void font_set_close(FontSet *set) {
    for (int i = 0; i < set->count; i++)
        face_close(&set->faces[i]);
    arena_release(&set->arena);
}

// ---- fonts for characters that the main one lacks

static int add_face(FontSet *set, const char *path, int number) {
    for (int i = WEIGHT_COUNT; i < set->count; i++)
        if (set->faces[i].path == path && set->faces[i].number == number) return i;
    if (set->count == MAX_FACES) return -1;
    return face_open(&set->faces[set->count], path, number) ? set->count++ : -1;
}

// Opens the listed fonts one after the other until one has the character.
static int search_list(FontSet *set, const char *list, u32 codepoint) {
    char name[64];
    while (next_name(&list, name)) {
        char *number_at = strchr(name, ':');
        int number = number_at ? number_at[1] - '0' : 0;
        if (number_at) *number_at = 0;
        const char *path = find_file(set, name);
        int face = path ? add_face(set, path, number) : -1;
        if (face >= 0 && font_glyph(&set->faces[face].font, codepoint)) return face;
    }
    return -1;
}

static int search_open_faces(const FontSet *set, u32 codepoint) {
    for (int i = WEIGHT_COUNT; i < set->count; i++)
        if (font_glyph(&set->faces[i].font, codepoint)) return i;
    return -1;
}

bool is_east_asian(u32 codepoint) {
    static const u32 RANGES[][2] = {
        {0x1100, 0x11ff}, {0x2e80, 0xd7ff}, {0xf900, 0xfaff}, {0xff00, 0xffef}, {0x20000, 0x3ffff}};
    for (size_t i = 0; i < COUNT(RANGES); i++)
        if (codepoint >= RANGES[i][0] && codepoint <= RANGES[i][1]) return true;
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
            int face = search_list(set, HAN_FONTS[(best + i) % HAN_COUNT], codepoint);
            if (face >= 0) return face;
        }
    }
    int face = search_list(set, GENERAL_FONTS, codepoint);
    return face >= 0 ? face : search_open_faces(set, codepoint);
}

// ---- the search through every font there is

// Opening them all takes far longer than a frame may, so this goes on between frames.

static void want_everywhere(WideSearch *search, u32 codepoint) {
    if (codepoint >= COUNT(search->asked) * 32) return; // no font has anything there
    u32 *asked = &search->asked[codepoint / 32], bit = 1u << codepoint % 32;
    if (*asked & bit) return;
    if (search->next || search->count == COUNT(search->wanted)) {
        search->again = true;
        return;
    }
    *asked |= bit;
    search->wanted[search->count++] = codepoint;
}

// Takes the characters that this font has off the list. Returns whether there were any.
static bool take_found(WideSearch *search, const Font *font) {
    size_t left = 0, count = search->count;
    for (size_t i = 0; i < count; i++)
        if (!font_glyph(font, search->wanted[i])) search->wanted[left++] = search->wanted[i];
    search->count = left;
    return left < count;
}

static void look_into(FontSet *set, const char *path) {
    Face face;
    if (!face_open(&face, path, 0)) return;
    bool useful = !face.font.italic && take_found(&set->search, &face.font);
    face_close(&face);
    if (useful && add_face(set, path, 0) >= 0) set->search.found = true;
}

bool font_set_search(FontSet *set) {
    enum { TIME_US = 4000 };
    WideSearch *search = &set->search;
    for (u64 start = now_us(); search->count && search->next < set->paths.len;) {
        look_into(set, set->paths.at[search->next++]);
        if (now_us() - start >= TIME_US) return true;
    }
    bool changed = search->found || search->again;
    search->found = search->again = false;
    search->count = search->next = 0;
    if (!changed) return false;
    memset(set->fallbacks, 0, sizeof set->fallbacks);
    set->generation++;
    return true;
}

// ---- choosing

int font_set_choose(FontSet *set, u32 codepoint, Weight weight) {
    if (face_glyph(&set->faces[weight], codepoint)) return weight;
    KnownFallback *known = &set->fallbacks[codepoint % COUNT(set->fallbacks)];
    if (known->codepoint != codepoint || known->han != set->han) {
        *known = (KnownFallback){codepoint, set->han, search_fallbacks(set, codepoint)};
        if (known->face < 0) want_everywhere(&set->search, codepoint);
    }
    return known->face >= 0 ? known->face : (int)weight;
}
