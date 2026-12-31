#include "help.h"
#include "base/buf.h"
#include "base/text.h"
#include <string.h>

const char *option_label(Arena *a, OptionId id) {
    const Option *o = option_info(id);
    return o->value ? str_fmt(a, "--%s <%s>", o->name, o->value) : str_fmt(a, "--%s", o->name);
}

const char *argument_label(Arena *a, const Argument *arg, bool is_required) {
    return str_fmt(a, is_required ? "<%s>" : "[%s]", arg->name);
}

const char *plain_usage(Arena *a, const Syntax *s, const char *path) {
    Buf b = {.arena = a};
    if (s->is_help) return str_fmt(a, "%s [COMMAND]...", path);
    buf_fmt(&b, "%s [OPTIONS]", path);
    for (size_t i = 0; i < s->argument_count; i++)
        buf_fmt(&b, " %s", argument_label(a, &s->arguments[i], !s->arguments[i].is_optional));
    if (s->children) buf_puts(&b, " <COMMAND>");
    return buf_str(&b);
}

static void write_children(Buf *b, const Syntax *s) {
    int width = 0;
    for (const Syntax *child = s->children; child->name; child++)
        width = MAX(width, (int)strlen(child->name));
    buf_puts(b, "\nCommands:\n");
    for (const Syntax *child = s->children; child->name; child++)
        buf_fmt(b, "  %-*s  %s\n", width, child->name, child->about);
}

static void write_arguments(Buf *b, const Syntax *s) {
    int width = 0;
    for (size_t i = 0; i < s->argument_count; i++)
        width = MAX(width, (int)strlen(s->arguments[i].name) + 2);
    buf_puts(b, "\nArguments:\n");
    for (size_t i = 0; i < s->argument_count; i++) {
        const Argument *arg = &s->arguments[i];
        buf_fmt(b, "  %-*s  %s\n", width, argument_label(b->arena, arg, !arg->is_optional),
                arg->help ? arg->help : "");
    }
}

static void write_options(Buf *b, const Syntax *s) {
    // "--sleep-mult <SLEEP_MULT>" is the longest, and every command takes it.
    enum { WIDTH = 25 };
    OptionList options = options_of(s);
    buf_puts(b, "\nOptions:\n");
    for (size_t i = 0; i < options.count; i++) {
        const Option *o = option_info(options.at[i]);
        if (o->letter)
            buf_fmt(b, "  -%c, ", o->letter);
        else
            buf_puts(b, "      ");
        buf_fmt(b, "%-*s  %s\n", WIDTH, option_label(b->arena, options.at[i]), o->help);
    }
}

const char *help_text(Arena *a, const Syntax *s, const char *path) {
    Buf b = {.arena = a};
    buf_fmt(&b, "%s\n\nUsage: %s\n", s->about, plain_usage(a, s, path));
    if (s->is_help) {
        buf_puts(&b, "\nArguments:\n  [COMMAND]...  Print help for the subcommand(s)\n");
        return buf_str(&b);
    }
    if (s->children) write_children(&b, s);
    if (s->argument_count) write_arguments(&b, s);
    write_options(&b, s);
    if (s == &ROOT)
        buf_puts(&b,
                 "\nValues: 50, +5, -10, 0x32, a choice name from 'features', or on/off/toggle.\n");
    return buf_str(&b);
}
