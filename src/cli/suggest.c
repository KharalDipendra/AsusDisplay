#include "suggest.h"
#include "base/buf.h"
#include "base/text.h"
#include <string.h>

// Jaro similarity: the share of characters two words have in common at roughly the same place, 0
// to 1.
static double similarity(const char *x, const char *y) {
    enum { LONGEST = 64 };
    size_t n = strlen(x), m = strlen(y);
    if (!n || !m || n > LONGEST || m > LONGEST) return 0;
    size_t half = MAX(n, m) / 2, reach = half ? half - 1 : 0;
    bool x_matched[LONGEST] = {0}, y_matched[LONGEST] = {0};
    size_t matches = 0;
    for (size_t i = 0; i < n; i++) {
        for (size_t j = i > reach ? i - reach : 0; j < MIN(m, i + reach + 1); j++) {
            if (x[i] != y[j] || y_matched[j]) continue;
            x_matched[i] = y_matched[j] = true;
            matches++;
            break;
        }
    }
    if (!matches) return 0;
    size_t out_of_order = 0;
    for (size_t i = 0, j = 0; i < n; i++) {
        if (!x_matched[i]) continue;
        while (!y_matched[j])
            j++;
        out_of_order += x[i] != y[j++];
    }
    double common = (double)matches;
    return (common / (double)n + common / (double)m
            + (common - (double)(out_of_order / 2)) / common)
           / 3.0;
}

// Words at or below this have nothing to do with each other.
static const double SIMILAR_ENOUGH = 0.7;

OptionId similar_option(const Syntax *s, const char *typed) {
    OptionList options = options_of(s);
    OptionId best = OPT_NONE;
    double best_score = SIMILAR_ENOUGH;
    for (size_t i = 0; i < options.count; i++) {
        double score = similarity(typed, option_info(options.at[i])->name);
        if (score <= SIMILAR_ENOUGH || score < best_score) continue;
        best = options.at[i];
        best_score = score;
    }
    return best;
}

const char *option_of_later_command(Arena *a, const Syntax *s, const char *typed,
                                    const char *const *words, size_t count) {
    for (size_t i = 0; i < count; i++) {
        for (const Syntax *child = s->children; child && child->name; child++) {
            OptionId id = str_eq(child->name, words[i]) ? similar_option(child, typed) : OPT_NONE;
            if (id) return str_fmt(a, "'%s --%s' exists", child->name, option_info(id)->name);
        }
    }
    return NULL;
}

typedef struct {
    const char *name;
    double score;
} Candidate;
typedef struct {
    Candidate at[64];
    size_t count;
} Candidates;

// The most similar one is last.
static void add_candidate(Candidates *list, const char *name, const char *typed) {
    double score = similarity(typed, name);
    if (score <= SIMILAR_ENOUGH || list->count == COUNT(list->at)) return;
    size_t place = list->count++;
    for (; place > 0 && list->at[place - 1].score > score; place--)
        list->at[place] = list->at[place - 1];
    list->at[place] = (Candidate){name, score};
}

const char *similar_commands(Arena *a, const Syntax *s, const char *typed) {
    Candidates list = {.count = 0};
    for (const Syntax *child = s->children; child->name; child++) {
        add_candidate(&list, child->name, typed);
        if (child->alias) add_candidate(&list, child->alias, typed);
    }
    if (!list.count) return NULL;
    Buf b = {.arena = a};
    buf_puts(&b, list.count == 1 ? "a similar subcommand exists: "
                                 : "some similar subcommands exist: ");
    for (size_t i = 0; i < list.count; i++)
        buf_fmt(&b, "%s'%s'", i ? ", " : "", list.at[i].name);
    return buf_str(&b);
}
