// The Linux side of the desktop as far as it works without a display server: the queue of events,
// keyboard layouts and accents, D-Bus messages, and cursor files.
#include "base/text.h"
#include "desktop/cursor_theme.h"
#include "desktop/dbus/dbus.h"
#include "desktop/desktop.h"
#include "desktop/keyboard.h"
#include "desktop/wayland/wayland.h"
#include "desktop/x11/x11.h"
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int failures;
static void check(bool ok, const char *what) {
    if (ok) return;
    printf("FAIL %s\n", what);
    failures++;
}

// ---- the queue of events

static DesktopEvent moved(int x) {
    return (DesktopEvent){.kind = EV_MOUSE_MOVE, .mouse = {.x = x}};
}
static DesktopEvent turned(float dy, u8 mods) {
    return (DesktopEvent){.kind = EV_WHEEL, .wheel = {.dy = dy, .mods = mods}};
}

static void test_queue_keeps_what_matters(void) {
    EventQueue q = {0};
    DesktopEvent e;
    queue_push(&q, moved(1));
    queue_push(&q, moved(2));
    queue_push(&q, (DesktopEvent){.kind = EV_MOUSE_DOWN, .mouse = {.x = 2, .button = MOUSE_LEFT}});
    queue_push(&q, moved(3));
    check(queue_pop(&q, &e) && e.kind == EV_MOUSE_MOVE && e.mouse.x == 2, "only the last move");
    check(queue_have(&q, EV_MOUSE_DOWN) && !queue_have(&q, EV_MOUSE_UP), "what the queue has");
    check(queue_pop(&q, &e) && e.kind == EV_MOUSE_DOWN, "a click stays between moves");
    check(queue_pop(&q, &e) && e.mouse.x == 3 && !queue_pop(&q, &e), "the move after a click");

    queue_push(&q, (DesktopEvent){.kind = EV_RESIZE, .resize = {.width = 100}});
    queue_push(&q, (DesktopEvent){.kind = EV_KEY_DOWN, .key = {.code = KEY_TAB}});
    queue_push(&q, (DesktopEvent){.kind = EV_RESIZE, .resize = {.width = 200}});
    check(queue_pop(&q, &e) && e.resize.width == 200, "the latest size takes the place of the old");
    check(queue_pop(&q, &e) && e.kind == EV_KEY_DOWN && !queue_pop(&q, &e), "one size is enough");
}

static void test_queue_adds_up_wheel(void) {
    EventQueue q = {0};
    DesktopEvent e;
    for (int i = 0; i < 1000; i++)
        queue_push(&q, turned(0.5f, i < 500 ? 0 : MOD_SHIFT));
    queue_push(&q, (DesktopEvent){.kind = EV_KEY_UP, .key = {.code = KEY_TAB}});
    float plain = 0, with_shift = 0;
    while (queue_pop(&q, &e) && e.kind == EV_WHEEL)
        *(e.wheel.mods ? &with_shift : &plain) += e.wheel.dy;
    check(e.kind == EV_KEY_UP, "many turns leave room for a key");
    check(plain == 250 && with_shift == 250, "turns are added up, with Shift apart");
}

static void test_full_queue(void) {
    EventQueue q = {0};
    DesktopEvent e;
    for (int i = 0; i < 300; i++)
        queue_push(&q, (DesktopEvent){.kind = EV_KEY_DOWN, .key = {.code = i}});
    size_t count = 0;
    for (; queue_pop(&q, &e); count++)
        check(e.key.code == (int)count, "keys come in order");
    check(count == COUNT(q.at), "a full queue loses the new ones");
}

// ---- symbols and accents

static void test_symbols(void) {
    static const struct {
        const char *name;
        u32 symbol, c;
    } SYMBOLS[] = {
        {"a", 'a', 'a'},
        {"eacute", 0xE9, 0xE9},
        {"EuroSign", 0x20AC, 0x20AC},
        {"Cyrillic_ya", 0x6D1, 0x44F},
        {"U20AC", 0x010020AC, 0x20AC},
        {"KP_5", 0xFFB5, '5'},
        {"Return", 0xFF0D, 0},
        {"NoSymbol", 0, 0},
        {"no_such_name", 0, 0},
    };
    for (size_t i = 0; i < COUNT(SYMBOLS); i++) {
        u32 symbol = symbol_from_name(SYMBOLS[i].name, strlen(SYMBOLS[i].name));
        check(symbol == SYMBOLS[i].symbol, SYMBOLS[i].name);
        check(symbol_char(symbol) == SYMBOLS[i].c, SYMBOLS[i].name);
    }
}

enum { DEAD_ACUTE = 0xFE51, MULTI_KEY = 0xFF20, SHIFT_LEFT = 0xFFE1, ESCAPE = 0xFF1B };

static void test_accents(void) {
    static const struct {
        u32 typed[4];
        const char *text;
    } SEQUENCES[] = {
        {{'x'}, "x"},
        {{DEAD_ACUTE, 'e'}, "é"},
        {{DEAD_ACUTE, SHIFT_LEFT, 'E'}, "É"},
        {{DEAD_ACUTE, ' '}, "'"},
        {{DEAD_ACUTE, DEAD_ACUTE}, "´"},
        {{DEAD_ACUTE, 'q'}, "'q"},
        {{DEAD_ACUTE, ESCAPE}, ""},
        {{DEAD_ACUTE, ESCAPE, 'e'}, "e"},
        {{MULTI_KEY, 's', 's'}, "ß"},
        {{MULTI_KEY, '\'', 'e'}, "é"},
        {{MULTI_KEY, 'e', '\''}, "é"},
        {{MULTI_KEY, '=', 'C'}, "€"},
        {{MULTI_KEY, 'q', 'q'}, ""},
    };
    for (size_t i = 0; i < COUNT(SEQUENCES); i++) {
        Compose c = {0};
        char all[64] = "";
        for (size_t k = 0; k < COUNT(SEQUENCES[i].typed) && SEQUENCES[i].typed[k]; k++) {
            char out[32];
            compose_feed(&c, SEQUENCES[i].typed[k], out);
            strcat(all, out);
        }
        check(str_eq(all, SEQUENCES[i].text), SEQUENCES[i].text);
    }
}

// ---- keyboard layouts

enum { KEYCODE_Q = 24, KEYCODE_1 = 10, KEYCODE_KP_7 = 79, KEYCODE_NUM_LOCK = 77 };
enum { MOD2 = 1 << 4 };

// French digits, a second layout with Cyrillic letters, a number pad, and Num Lock as the layout's
// own modifier.
static const char LAYOUT[] =
    "xkb_keymap {\n"
    "xkb_keycodes \"evdev\" { minimum = 8; <AE01> = 10; <AD01> = 24; <NMLK> = 77; <KP7> = 79; };\n"
    "xkb_types \"complete\" { virtual_modifiers NumLock;\n"
    " type \"ONE_LEVEL\" { modifiers= none; level_name[Level1]= \"Any\"; };\n"
    " type \"TWO_LEVEL\" { modifiers= Shift; map[Shift]= Level2; };\n"
    " type \"ALPHABETIC\" { modifiers= Shift+Lock; map[Shift]= Level2; map[Lock]= Level2; };\n"
    " type \"KEYPAD\" { modifiers= Shift+NumLock; map[NumLock]= Level2; map[Shift]= Level2; }; };\n"
    "xkb_compatibility \"complete\" { interpret Any+AnyOf(all) { action= NoAction(); }; };\n"
    "xkb_symbols \"pc\" { name[Group1]=\"French\";\n"
    " key <AE01> { [ ampersand, 1 ] };\n"
    " key <AD01> { type= \"ALPHABETIC\", symbols[Group1]= [ q, Q ],\n"
    "              symbols[Group2]= [ Cyrillic_shorti, Cyrillic_SHORTI ] };\n"
    " key <NMLK> { [ Num_Lock ] };\n"
    " key <KP7> { [ KP_Home, KP_7 ] };\n"
    " modifier_map Mod2 { <NMLK> }; }; };\n";

static void check_layout(const Keymap *map, const char *who) {
    check(keymap_symbol(map, KEYCODE_Q, 0, 0) == 'q', who);
    check(keymap_symbol(map, KEYCODE_Q, STATE_SHIFT, 0) == 'Q', who);
    check(keymap_symbol(map, KEYCODE_Q, STATE_LOCK, 0) == 'Q', who);
    check(keymap_symbol(map, KEYCODE_Q, STATE_SHIFT | STATE_LOCK, 0) == 'q', who);
    // Ctrl isn't one of those that matter.
    check(keymap_symbol(map, KEYCODE_Q, STATE_SHIFT | STATE_CTRL, 0) == 'Q', who);
    check(symbol_char(keymap_symbol(map, KEYCODE_KP_7, MOD2, 0)) == '7', who);
    check(map->num_lock == MOD2, who);

    check(keymap_key(map, KEYCODE_Q, STATE_SHIFT, 0) == 'Q', who);
    check(keymap_key(map, KEYCODE_1, 0, 0) == '1', who);
    check(keymap_key(map, KEYCODE_KP_7, 0, 0) == KEY_HOME, who);
    check(keymap_find(map, 'Q') == KEYCODE_Q && !keymap_find(map, KEY_F12), who);
}

static void test_layout_from_text(void) {
    Keymap map = {0};
    check(wayland_keymap_read(&map, LAYOUT), "layout as text");
    check_layout(&map, "layout as text");
    check(symbol_char(keymap_symbol(&map, KEYCODE_Q, 0, 1)) == 0x439, "the second layout");
    check(keymap_key(&map, KEYCODE_Q, 0, 1) == 'Q', "a shortcut in the second layout");

    // Cut anywhere, it must still end.
    char part[sizeof LAYOUT];
    for (size_t len = 0; len < sizeof LAYOUT; len++) {
        copy_text(part, len + 1, LAYOUT);
        wayland_keymap_read(&map, part);
    }
    check(!wayland_keymap_read(&map, "no layout"), "text that is no layout");
    arena_release(&map.arena);
}

// The same layout without its Cyrillic half, as X11 answers GetMap.
static ByteQueue make_keymap_reply(void) {
    enum { FIRST = KEYCODE_1, LAST = KEYCODE_KP_7, SYMBOLS = 7 };
    static const struct {
        u8 keycode, type;
        u32 symbols[2];
    } KEYS[] = {
        {KEYCODE_1, 1, {'&', '1'}},
        {KEYCODE_Q, 1, {'q', 'Q'}},
        {KEYCODE_NUM_LOCK, 0, {SYMBOL_NUM_LOCK}},
        {KEYCODE_KP_7, 2, {0xFF95, 0xFFB7}},
    };
    const u8 header[40] = {
        [0] = 1,
        [15] = 3, // types
        [17] = FIRST, [18] = SYMBOLS, [20] = LAST - FIRST + 1, [31] = KEYCODE_NUM_LOCK,
        [33] = 1, // entries of the modifier map
    };
    // Its modifiers twice, two bytes of virtual ones, levels, entries, whether some stay in force.
    // Then the entries: active, modifiers, level, modifiers again, and four bytes we don't need.
    // clang-format off
    const u8 types[] = {
        0, 0, 0, 0, 1, 0, 0, 0,
        3, 3, 0, 0, 2, 2, 0, 0,
        1, 1, 1, 1, 0, 0, 0, 0,
        1, 2, 1, 2, 0, 0, 0, 0,
        MOD2 | 1, MOD2 | 1, 0, 0, 2, 2, 1, 0,
        1, MOD2, 1, MOD2, 0, 0, 0, 0,
        0, 1, 1, 1, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,                          // what stays in force
    };
    // clang-format on
    ByteQueue b = {0};
    bytes_put(&b, header, sizeof header);
    bytes_put(&b, types, sizeof types);
    for (int code = FIRST; code <= LAST; code++) {
        const u32 *symbols = NULL;
        // Types of the four groups, the number of groups, width, and how many symbols follow.
        u8 key[8] = {0};
        for (size_t i = 0; i < COUNT(KEYS); i++) {
            if (KEYS[i].keycode != code) continue;
            symbols = KEYS[i].symbols;
            key[0] = KEYS[i].type;
            key[4] = 1;
            key[5] = key[6] = symbols[1] ? 2 : 1;
        }
        bytes_put(&b, key, sizeof key);
        bytes_put(&b, symbols, key[6] * sizeof(u32));
    }
    bytes_put(&b, (const u8[]){KEYCODE_NUM_LOCK, MOD2}, 2);
    return b;
}

static void test_layout_from_x11(void) {
    ByteQueue reply = make_keymap_reply();
    Keymap map = {0};
    check(x11_keymap_read(&map, reply.at, bytes_len(&reply)), "layout from X11");
    check_layout(&map, "layout from X11");
    check(keymap_symbol(&map, KEYCODE_KP_7, STATE_SHIFT, 0) == 0xFF95, "an entry switched off");

    // Cut off, in memory of just that size, so that reading past it would be noticed.
    size_t map_start = bytes_len(&reply) - 2;
    for (size_t len = 0; len < map_start; len++) {
        ByteQueue part = {0};
        bytes_put(&part, reply.at, len);
        check(!x11_keymap_read(&map, part.at, len), "a layout cut off");
        bytes_free(&part);
    }
    arena_release(&map.arena);
    bytes_free(&reply);
}

// ---- D-Bus

// Two ends of a connection, as the bus would sit between them.
typedef struct {
    DBus here, there;
} Line;
static Line line_open(void) {
    int ends[2];
    check(!socketpair(AF_UNIX, SOCK_STREAM, 0, ends), "socketpair");
    return (Line){.here = {.fd = ends[0]}, .there = {.fd = ends[1]}};
}
static void line_close(Line *l) {
    dbus_close(&l->here);
    dbus_close(&l->there);
}

static void test_message(void) {
    Line l = line_open();
    dbus_begin_call(&l.here, "org.example.App", "/Menu", "org.example.Menu", "Show",
                    "ybsa{sv}(iu)t");
    BusWriter *w = &l.here.out;
    put_byte(w, 7);
    put_bool(w, true);
    put_text(w, "é");
    BusArray entries = put_array(w, 8);
    put_entry_text(w, "title", "Open");
    put_entry_u32(w, "size", "u", 32);
    put_array_end(w, entries);
    put_struct(w);
    put_i32(w, -5);
    put_u32(w, 6);
    put_struct(w);
    put_u32(w, 1);
    put_u32(w, 2);
    u32 serial = dbus_send(&l.here);
    check(serial, "sending");

    DBusMessage m = {0};
    check(dbus_receive_bytes(&l.there, 1, 1000) && dbus_next(&l.there, &m), "receiving");
    check(m.kind == BUS_CALL && m.wants_reply && m.serial == serial, "a call");
    check(str_eq(m.path, "/Menu") && str_eq(m.interface, "org.example.Menu"), "where it goes");
    check(str_eq(m.member, "Show") && str_eq(m.error, "") && str_eq(m.sender, ""), "its fields");

    BusReader r = dbus_body(&m);
    check(read_byte(&r) == 7 && read_u32(&r) == 1 && str_eq(read_text_value(&r), "é"), "values");
    BusReader dictionary = read_array(&r);
    check(read_item(&dictionary) && read_struct(&dictionary), "a dictionary");
    check(str_eq(read_text_value(&dictionary), "title"), "its first key");
    // The value is left unread: the next entry must still be found.
    check(read_item(&dictionary) && read_struct(&dictionary), "its second entry");
    check(str_eq(read_text_value(&dictionary), "size"), "its second key");
    BusReader value = read_variant(&dictionary);
    check(reader_is(&value, "u") && read_u32(&value) == 32, "a variant");
    check(!read_item(&dictionary) && dictionary.ok, "the end of the dictionary");
    check(read_struct(&r) && read_u32(&r) == (u32)-5 && read_u32(&r) == 6, "a struct");
    check(read_u64(&r) == (2ull << 32 | 1) && r.ok && reader_is(&r, ""), "a long number");
    check(!read_u32(&r) && !r.ok, "nothing after the end");
    line_close(&l);
}

static void test_answer(void) {
    Line l = line_open();
    DBusMessage m = {0};
    dbus_begin_call(&l.here, "org.example.App", "/", "org.example.App", "Quit", "");
    u32 serial = dbus_send(&l.here);
    check(dbus_receive_bytes(&l.there, 1, 1000) && dbus_next(&l.there, &m), "the call");
    dbus_reply_error(&l.there, &m, "org.example.Error", "no");
    check(dbus_receive_bytes(&l.here, 1, 1000) && dbus_next(&l.here, &m), "the answer");
    check(m.kind == BUS_ERROR && m.reply_to == serial, "which call it answers");
    check(str_eq(m.error, "org.example.Error") && !m.wants_reply, "an error answer");
    line_close(&l);
}

static void test_damaged_message(void) {
    // A text said to be longer than the message.
    Line l = line_open();
    DBusMessage m = {0};
    dbus_begin_signal(&l.here, "/", "org.example.App", "News", "s");
    put_u32(&l.here.out, 1000);
    dbus_send(&l.here);
    check(dbus_receive_bytes(&l.there, 1, 1000) && dbus_next(&l.there, &m), "a damaged signal");
    BusReader r = dbus_body(&m);
    check(str_eq(read_text_value(&r), "") && !r.ok, "a text that is too long");

    // Something that isn't D-Bus at all.
    check(dbus_send_bytes(&l.here, "HTTP/1.1 200 OK\r\n\r\n", 19), "sending something else");
    dbus_receive_bytes(&l.there, 1, 1000);
    check(!dbus_next(&l.there, &m) && l.there.failed, "something else ends the connection");
    line_close(&l);

    check(signature_is_valid("a{sv}(iu)aas") && signature_is_valid(""), "signatures");
    check(!signature_is_valid("a") && !signature_is_valid("(i") && !signature_is_valid("i)"),
          "signatures that are not whole");
}

static void test_percent(void) {
    Arena a = {0};
    check(str_eq(percent_decode(&a, "/a%20b%C3%A9%4"), "/a bé%4"), "percent signs in an address");
    arena_release(&a);
}

// ---- cursor files

static void test_cursor_file(void) {
    // Two pictures: 24 and 48 pixels in name, 1 by 1 and 2 by 1 in truth.
    enum { FIRST_IMAGE = 16 + 2 * 12, SECOND_IMAGE = FIRST_IMAGE + 36 + 4 };
    enum { IMAGE = (int)0xFFFD0002 };
    // clang-format off
    static const int FILE_WORDS[] = {
        0x72756358, 16, 0x10000, 2,                      // Xcur
        IMAGE, 24, FIRST_IMAGE,
        IMAGE, 48, SECOND_IMAGE,
        36, IMAGE, 24, 1, 1, 1, 0, 0, 0, 0x11111111,
        36, IMAGE, 48, 1, 2, 1, 1, 0, 0, 0x22222222, 3,
    };
    // clang-format on
    Arena a = {0};
    CursorImage image;
    Bytes file = {(u8 *)str_dupn(&a, (const char *)FILE_WORDS, sizeof FILE_WORDS),
                  sizeof FILE_WORDS};
    check(cursor_parse(&a, file, 30, &image) && image.width == 1, "the nearest size below");
    check(image.pixels[0] == 0x11111111, "its picture");
    check(cursor_parse(&a, file, 64, &image) && image.width == 2 && image.height == 1, "above");
    check(image.hot_x == 1 && image.pixels[1] == 3, "the point that clicks");
    file.len--;
    check(!cursor_parse(&a, file, 64, &image), "a picture cut off");
    file.len = 20;
    check(!cursor_parse(&a, file, 24, &image), "a table cut off");
    arena_release(&a);
}

int main(void) {
    test_queue_keeps_what_matters();
    test_queue_adds_up_wheel();
    test_full_queue();
    test_symbols();
    test_accents();
    test_layout_from_text();
    test_layout_from_x11();
    test_message();
    test_answer();
    test_damaged_message();
    test_percent();
    test_cursor_file();
    if (!failures) puts("ok");
    return failures != 0;
}
