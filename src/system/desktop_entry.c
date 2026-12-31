#include "desktop_entry.h"
#include "base/buf.h"
#include "base/str_list.h"
#include "base/text.h"
#include <string.h>

// One word of an Exec= line with its quotes and backslashes resolved. Leaves `*p` behind the word.
static char *exec_word(Arena *a, const char **p) {
    Buf word = {.arena = a};
    const char *s = *p;
    for (char quote = 0; *s; s++) {
        if (quote && *s == quote) {
            quote = 0;
            continue;
        }
        if (!quote && (*s == '"' || *s == '\'')) {
            quote = *s;
            continue;
        }
        if (!quote && is_space((u8)*s)) break;
        if (*s == '\\' && quote != '\'') {
            if (!*++s) break;
        }
        buf_putc(&word, *s);
    }
    *p = s;
    return buf_str(&word);
}

// The name of the program in an Exec= line. It is the first word that is neither "env" nor one of
// its VAR=value settings.
static char *exec_program(Arena *a, const char *exec) {
    while (*exec) {
        while (is_space((u8)*exec))
            exec++;
        bool quoted = *exec == '"' || *exec == '\'';
        char *word = exec_word(a, &exec);
        bool is_env = str_eq(word, "env") || str_ends(word, "/env") || strchr(word, '=');
        if (*word && (quoted || !is_env)) return exe_basename(a, word);
    }
    return NULL;
}

bool desktop_entry_parse(Arena *a, const char *text, InstalledApp *out) {
    *out = (InstalledApp){0};
    bool in_entry = false;
    StrList lines = str_split(a, text, '\n');
    for (size_t i = 0; i < lines.len; i++) {
        const char *line = str_trim(a, lines.at[i]);
        if (*line == '[') {
            in_entry = str_eq(line, "[Desktop Entry]");
            continue;
        }
        if (!in_entry) continue;
        if (str_eqi(line, "NoDisplay=true")) return false;
        if (!out->name && str_starts(line, "Name="))
            out->name = str_trim(a, line + strlen("Name="));
        if (!out->process && str_starts(line, "Exec="))
            out->process = exec_program(a, line + strlen("Exec="));
    }
    return out->name && out->process;
}
