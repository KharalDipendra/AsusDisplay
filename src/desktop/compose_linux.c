// Dead keys and the Compose key: an accent typed before its letter, and two characters that make a
// third.
#include "keyboard.h"
#include "base/text.h"
#include "base/utf8.h"
#include <string.h>

enum { SYMBOL_COMPOSE = 0xFF20 };

// `dead` is the symbol of the dead key and `key` stands for the accent after the Compose key.
// `alone` is what a space after the dead key gives, `twice` the dead key again. `plain` and
// `accented` run in step.
static const struct {
    u16 dead;
    char key;
    const char *alone, *twice, *plain, *accented;
} ACCENTS[] = {
    {0xFE50, '`', "`", "`", "AaEeIiNnOoUuWwYy", "ÀàÈèÌìǸǹÒòÙùẀẁỲỳ"},
    {0xFE51, '\'', "'", "´", "AaCcEeGgIiKkLlMmNnOoPpRrSsUuWwYyZzΑαΕεΗηΙιΟοΥυΩω",
     "ÁáĆćÉéǴǵÍíḰḱĹĺḾḿŃńÓóṔṕŔŕŚśÚúẂẃÝýŹźΆάΈέΉήΊίΌόΎύΏώ"},
    {0xFE52, '^', "^", "^", "AaCcEeGgHhIiJjOoSsUuWwYyZz", "ÂâĈĉÊêĜĝĤĥÎîĴĵÔôŜŝÛûŴŵŶŷẐẑ"},
    {0xFE53, '~', "~", "~", "AaEeIiNnOoUuVvYy", "ÃãẼẽĨĩÑñÕõŨũṼṽỸỹ"},
    {0xFE54, '_', "¯", "¯", "AaEeGgIiOoUuYy", "ĀāĒēḠḡĪīŌōŪūȲȳ"},
    {0xFE55, '(', "˘", "˘", "AaEeGgIiOoUu", "ĂăĔĕĞğĬĭŎŏŬŭ"},
    {0xFE56, '.', "˙", "˙", "AaBbCcDdEeFfGgHhIMmNnOoPpRrSsTtWwXxYyZz",
     "ȦȧḂḃĊċḊḋĖėḞḟĠġḢḣİṀṁṄṅȮȯṖṗṘṙṠṡṪṫẆẇẊẋẎẏŻż"},
    {0xFE57, '"', "\"", "¨", "AaEeHhIiOotUuWwXxYyΙιΥυ", "ÄäËëḦḧÏïÖöẗÜüẄẅẌẍŸÿΪϊΫϋ"},
    {0xFE58, 'o', "˚", "˚", "AaUuwy", "ÅåŮůẘẙ"},
    {0xFE59, '=', "˝", "˝", "OoUu", "ŐőŰű"},
    {0xFE5A, '<', "ˇ", "ˇ", "AaCcDdEeGgHhIijKkLlNnOoRrSsTtUuZz",
     "ǍǎČčĎďĚěǦǧȞȟǏǐǰǨǩĽľŇňǑǒŘřŠšŤťǓǔŽž"},
    {0xFE5B, ',', "¸", "¸", "CcDdEeGgHhKkLlNnRrSsTt", "ÇçḐḑȨȩĢģḨḩĶķĻļŅņŖŗŞşŢţ"},
    {0xFE5C, ';', "˛", "˛", "AaEeIiOoUu", "ĄąĘęĮįǪǫŲų"},
    {0xFE60, '!', ".", ".", "AaBbDdEeHhIiKkLlMmNnOoRrSsTtUuVvWwYyZz",
     "ẠạḄḅḌḍẸẹḤḥỊịḲḳḶḷṂṃṆṇỌọṚṛṢṣṬṭỤụṾṿẈẉỴỵẒẓ"},
    {0xFE61, '?', "?", "?", "AaEeIiOoUuYy", "ẢảẺẻỈỉỎỏỦủỶỷ"},
    {0xFE62, '+', "ʼ", "ʼ", "OoUu", "ƠơƯư"},
    {0xFE63, '/', "/", "/", "BbDdGgHhIiLlOoTtZz", "ɃƀĐđǤǥĦħƗɨŁłØøŦŧƵƶ"},
};

// What else the Compose key makes: a pair in either order, and its result.
static const char *const PAIRS[][2] = {
    {"ss", "ß"}, {"ae", "æ"}, {"AE", "Æ"}, {"oe", "œ"}, {"OE", "Œ"}, {"oo", "°"},
    {"??", "¿"}, {"!!", "¡"}, {"<<", "«"}, {">>", "»"}, {"c=", "€"}, {"e=", "€"},
    {"C=", "€"}, {"L-", "£"}, {"y=", "¥"}, {"c|", "¢"}, {"oc", "©"}, {"or", "®"},
    {"tm", "™"}, {"mu", "µ"}, {"+-", "±"}, {"xx", "×"}, {":-", "÷"}, {"12", "½"},
    {"14", "¼"}, {"34", "¾"}, {"^1", "¹"}, {"^2", "²"}, {"^3", "³"}, {"..", "…"},
    {"th", "þ"}, {"TH", "Þ"}, {"dh", "ð"}, {"DH", "Ð"}, {"so", "§"}, {"p!", "¶"},
};

static void append(char out[32], const char *text) {
    size_t used = strlen(out);
    copy_text(out + used, 32 - used, text);
}

static void append_char(char out[32], u32 c) {
    char text[5] = {0};
    if (c) utf8_put(text, c);
    append(out, text);
}

// -1 when the symbol is no dead key.
static int find_dead(u32 symbol) {
    for (int i = 0; i < (int)COUNT(ACCENTS); i++)
        if (ACCENTS[i].dead == symbol) return i;
    return -1;
}

// 0 when the letter doesn't exist with this accent.
static u32 with_accent(int accent, u32 letter) {
    const char *plain = ACCENTS[accent].plain, *accented = ACCENTS[accent].accented;
    for (u32 c; (c = utf8_next(&plain));) {
        u32 result = utf8_next(&accented);
        if (c == letter) return result;
    }
    return 0;
}

static void finish_dead(int accent, u32 symbol, char out[32]) {
    u32 letter = symbol_char(symbol), result = with_accent(accent, letter);
    if (result) {
        append_char(out, result);
    } else if (symbol == ACCENTS[accent].dead) {
        append(out, ACCENTS[accent].twice);
    } else if (letter) {
        append(out, ACCENTS[accent].alone);
        if (letter != ' ') append_char(out, letter);
    }
    // Otherwise it was Escape or Backspace: the person thought better of it.
}

static bool append_pair(u32 first, u32 second, char out[32]) {
    for (size_t i = 0; i < COUNT(PAIRS); i++) {
        u32 a = (u32)PAIRS[i][0][0], b = (u32)PAIRS[i][0][1];
        if ((a != first || b != second) && (a != second || b != first)) continue;
        append(out, PAIRS[i][1]);
        return true;
    }
    return false;
}

static void finish_compose(u32 first, u32 second, char out[32]) {
    if (append_pair(first, second, out)) return;
    for (int i = 0; i < (int)COUNT(ACCENTS); i++) {
        u32 key = (u32)ACCENTS[i].key, letter = 0;
        if (first == key)
            letter = second;
        else if (second == key)
            letter = first;
        u32 result = letter ? with_accent(i, letter) : 0;
        if (!result) continue;
        append_char(out, result);
        return;
    }
}

void compose_feed(Compose *c, u32 symbol, char out[32]) {
    out[0] = 0;
    // Shift for the second letter doesn't end a sequence.
    if (symbol_is_modifier(symbol)) return;
    u32 letter = symbol_char(symbol);
    Compose before = *c;
    *c = (Compose){0};
    if (before.first == SYMBOL_COMPOSE && before.second) {
        if (letter) finish_compose(before.second, letter, out);
    } else if (before.first == SYMBOL_COMPOSE) {
        if (letter) *c = (Compose){SYMBOL_COMPOSE, letter};
    } else if (before.first) {
        finish_dead(find_dead(before.first), symbol, out);
    } else if (symbol == SYMBOL_COMPOSE || find_dead(symbol) >= 0) {
        c->first = symbol;
    } else {
        append_char(out, letter);
    }
}
