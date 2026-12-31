// What the widgets do when they are clicked, dragged and typed into. Events are made here and the picture goes to plain memory.
#include "../src/gui/desktop.h"
#include "../src/gui/ui_core.h"
#include <stdio.h>
#include <stdlib.h>

enum { WIDTH = 900, HEIGHT = 600 };
static u32 pixels[WIDTH * HEIGHT];
static char clipboard[600];
static int failures;

char *clipboard_get(Arena *a) { return clipboard[0] ? str_dup(a, clipboard) : NULL; }
void clipboard_set(const char *text) { copy_text(clipboard, sizeof clipboard, text); }

#define CHECK(condition) check((condition), #condition, __LINE__)
static void check(bool ok, const char *what, int line) {
    if (ok) return;
    printf("FAIL line %d: %s\n", line, what);
    failures++;
}

// ---------------------------------------------------------------- driving it

static void (*page)(void);
static size_t painted;                                      // rectangles changed since the last event

static int run(void) {
    int frames = 0;
    painted = 0;
    while (ui_timeout() == 0 && frames < 50) {
        size_t count;
        ui_frame_begin(WIDTH, HEIGHT, 1);
        page();
        ui_frame_end(pixels, WIDTH, &count);
        painted += count;
        frames++;
    }
    CHECK(frames < 50);                                     // it has to come to rest
    return frames;
}
static void show(void (*what)(void)) {
    ui_stop();
    Err err;
    if (!ui_start(&err)) { printf("cannot start: %s\n", err.msg); exit(1); }
    page = what;
    run();
}

static void send(Event e) { ui_event(&e); }
static void move(int x, int y) { send((Event){.kind = EV_MOUSE_MOVE, .x = x, .y = y}); }
static void down(int x, int y, int clicks) { send((Event){.kind = EV_MOUSE_DOWN, .button = MOUSE_LEFT, .x = x, .y = y,
                                                          .clicks = clicks}); }
static void up(int x, int y) { send((Event){.kind = EV_MOUSE_UP, .button = MOUSE_LEFT, .x = x, .y = y, .clicks = 1}); }
static void click(int x, int y) {
    down(x, y, 1);
    up(x, y);
    run();
}
static void wheel(int x, int y, float dy, u8 mods) {
    move(x, y);
    send((Event){.kind = EV_WHEEL, .dy = dy, .mods = mods});
    run();
}
static void key(int code, u8 mods) {
    send((Event){.kind = EV_KEY_DOWN, .key = code, .mods = mods});
    run();
}
static void type(const char *text) {
    Event e = {.kind = EV_TEXT};
    copy_text(e.text, sizeof e.text, text);
    send(e);
    run();
}

static Rect place(const char *id) {
    const Hit *h = input_find(ui_id(id));
    if (!h) printf("nothing on screen has the id %s\n", id);
    CHECK(h != NULL);
    return h ? h->at : (Rect){-100, -100, 1, 1};
}
static void click_on(const char *id) {
    Rect r = place(id);
    click(r.x + r.w / 2, r.y + r.h / 2);
}

// ---------------------------------------------------------------- buttons and switches

static struct { int presses, disabled; bool on; } buttons;
static void button_page(void) {
    ui_card("Buttons");
    buttons.presses += ui_button_row("press", "Press", NO_HINT, "Press", BUTTON_NORMAL, false);
    buttons.disabled += ui_button_row("off", "Off", NO_HINT, "Off", BUTTON_NORMAL, true);
    if (ui_switch_row("switch", "Switch", NO_HINT, buttons.on, false)) buttons.on = !buttons.on;
    ui_end();
}
static void test_buttons(void) {
    show(button_page);
    click_on("press");
    CHECK(buttons.presses == 1);
    CHECK(input_find(ui_id("off")) == NULL);
    Rect r = place("press");
    down(r.x + 3, r.y + 3, 1);                              // two quick clicks before any frame
    up(r.x + 3, r.y + 3);
    down(r.x + 3, r.y + 3, 2);
    up(r.x + 3, r.y + 3);
    run();
    CHECK(buttons.presses == 3);
    down(r.x + 3, r.y + 3, 1);                              // changed their mind
    up(r.x - 60, r.y + 3);
    run();
    CHECK(buttons.presses == 3);
    click_on("switch");
    CHECK(buttons.on);
    click_on("switch");
    CHECK(!buttons.on);
    CHECK(buttons.disabled == 0);

    key(KEY_TAB, 0);
    CHECK(input.focus == ui_id("press") || input.focus == ui_id("switch"));
    show(button_page);
    key(KEY_TAB, 0);
    key(KEY_SPACE, 0);
    CHECK(buttons.presses == 4);
    key(KEY_TAB, 0);
    key(KEY_ENTER, 0);
    CHECK(buttons.on);
    key(KEY_TAB, 0);
    CHECK(input.focus == ui_id("press"));
    key(KEY_TAB, MOD_SHIFT);
    CHECK(input.focus == ui_id("switch"));
}

// ---------------------------------------------------------------- sliders

static struct { int value, changes; bool refuse; } slider;
static void slider_page(void) {
    ui_card("Slider");
    int v = ui_slider_row("slider", "Slider", NO_HINT, slider.value, 100, NULL, false);
    ui_end();
    if (v < 0) return;
    slider.changes++;
    if (!slider.refuse) slider.value = v;
}
static void test_slider(void) {
    slider.value = 50;
    show(slider_page);
    Rect r = place("slider");
    int y = r.y + r.h / 2;
    click(r.x + 8, y);
    CHECK(slider.value == 0);
    click(r.x + r.w - 8, y);
    CHECK(slider.value == 100);
    click(r.x + r.w / 2, y);
    CHECK(slider.value == 50);

    down(r.x + r.w / 2, y, 1);
    for (int x = 0; x <= 300; x += 10) move(r.x + r.w / 2 + x, y + 200);
    run();
    CHECK(slider.value == 100);                             // follows far outside
    move(r.x - 500, y);
    up(r.x - 500, y);
    run();
    CHECK(slider.value == 0);
    move(r.x + r.w / 2, y);
    run();
    CHECK(slider.value == 0);                               // the button is up again

    wheel(r.x + 20, y, 1, 0);
    CHECK(slider.value == 1);
    wheel(r.x + 20, y, 3, MOD_SHIFT);
    CHECK(slider.value == 6);
    wheel(r.x + 20, y, -1, 0);
    CHECK(slider.value == 5);
    wheel(r.x + 20, y, -0.4f, 0);
    CHECK(slider.value == 5);
    wheel(r.x + 20, y, -0.4f, 0);
    wheel(r.x + 20, y, -0.4f, 0);
    CHECK(slider.value == 4);                               // three small moves of a touchpad make one step

    key(KEY_RIGHT, 0);
    key(KEY_UP, 0);
    key(KEY_LEFT, 0);
    CHECK(slider.value == 5);
    key(KEY_RIGHT, MOD_SHIFT);
    CHECK(slider.value == 10);
    key(KEY_END, 0);
    CHECK(slider.value == 100);

    slider.refuse = true;                                   // a page that keeps the old value must not make it spin
    slider.changes = 0;
    down(r.x + 50, y, 1);
    run();
    CHECK(slider.changes == 1);
    up(r.x + 50, y);
    run();
    slider.refuse = false;
}

// ---------------------------------------------------------------- choices and menus

static const Option fruits[] = {{"a", "Apple"}, {"b", "Banana"}, {"c", "Cherry"}, {"d", "Date"}, {"e", "Elderberry"},
                                {"f", "Fig"}, {"g", "Grape"}, {"h", "Honeydew"}, {"i", "Imbe"},
                                {"j", "Jackfruit"}, {"k", "Kiwi"}, {"l", "Lemon"}, {"m", "Mango"}};
static struct { int segment, choice, below; } choices;
static void choice_page(void) {
    ui_card("Choices");
    int s = ui_segmented_row("segment", "One of three", NO_HINT, fruits, 3, fruits[choices.segment].value, false);
    if (s >= 0) choices.segment = s;
    int d = ui_dropdown_row("drop", "One of many", NO_HINT, fruits, COUNT(fruits),
                            choices.choice < 0 ? NULL : fruits[choices.choice].value, false, NULL);
    if (d >= 0) choices.choice = d;
    ui_end();
    choices.below += ui_button("below", "A wide button below the menu", BUTTON_NORMAL, false);
}
static void test_choices(void) {
    choices.choice = -1;
    show(choice_page);
    click_on("segment-c");
    CHECK(choices.segment == 2);
    click_on("drop");
    CHECK(open_menu == ui_id("drop"));
    click_on("drop-opt-b");
    CHECK(choices.choice == 1 && !open_menu);
    click_on("drop");
    click_on("drop");
    CHECK(!open_menu && choices.choice == 1);
    click_on("drop");
    click_on("segment-a");                                  // a click beside the menu closes it and still counts
    CHECK(!open_menu && choices.segment == 0);
    click_on("drop");
    key(KEY_ESCAPE, 0);
    CHECK(!open_menu);

    key(KEY_DOWN, 0);                                       // the trigger still has the keyboard
    CHECK(open_menu != 0);
    for (int i = 0; i < 20; i++) key(KEY_DOWN, 0);
    Rect menu = place("drop-menu"), last = place("drop-opt-m");
    CHECK(last.y >= menu.y && last.y + last.h <= menu.y + menu.h);  // it scrolled along
    key(KEY_ENTER, 0);
    CHECK(choices.choice == 12 && !open_menu);

    click_on("drop");
    menu = place("drop-menu");
    CHECK(menu.h == 320);
    wheel(menu.x + 20, menu.y + 20, 30, 0);
    CHECK(place("drop-opt-a").y > menu.y);
    wheel(menu.x + 20, menu.y + 20, -1, 0);
    CHECK(place("drop-opt-a").y < menu.y);
    click(menu.x + menu.w / 2, menu.y + menu.h - 10);
    CHECK(choices.choice >= 8 && !open_menu && choices.below == 0);
    click_on("drop");
    key(KEY_TAB, 0);
    CHECK(!open_menu);
}

// ---------------------------------------------------------------- text field

static TextField field;
static int entered;
static void field_page(void) {
    ui_hbox_fill(8);
    entered += ui_text_field("field", &field, "Type here", false);
    ui_button("other", "Other", BUTTON_NORMAL, false);
    ui_end();
}
static bool text_is(const char *s) { return str_eq(field.text, s); }
static void test_field(void) {
    show(field_page);
    type("not in the field");
    CHECK(text_is(""));
    click_on("field");
    type("hello world");
    CHECK(text_is("hello world") && field.cursor == 11);
    key(KEY_HOME, 0);
    key(KEY_RIGHT, 0);
    key(KEY_DELETE, 0);
    CHECK(text_is("hllo world"));
    key(KEY_END, 0);
    key(KEY_BACKSPACE, MOD_CTRL);
    CHECK(text_is("hllo "));
    key('A', MOD_CTRL);
    type("日本語");
    CHECK(text_is("日本語"));
    key(KEY_LEFT, 0);
    key(KEY_BACKSPACE, 0);
    CHECK(text_is("日語"));
    key(KEY_ENTER, 0);
    CHECK(entered == 1);

    text_field_set(&field, "one two three");
    key(KEY_LEFT, MOD_CTRL);
    CHECK(field.cursor == 8);
    key(KEY_LEFT, MOD_CTRL | MOD_SHIFT);
    CHECK(field.cursor == 4 && field.anchor == 8);
    key('C', MOD_CTRL);
    CHECK(str_eq(clipboard, "two "));
    key('X', MOD_CTRL);
    CHECK(text_is("one three"));
    key(KEY_END, 0);
    clipboard_set(" four\nsecond line");
    key('V', MOD_CTRL);
    CHECK(text_is("one three four"));
    key(KEY_RIGHT, MOD_CTRL);
    key(KEY_HOME, MOD_SHIFT);
    key(KEY_RIGHT, 0);
    CHECK(field.cursor == 14 && field.anchor == 14);        // leaves the selection at its right end

    Rect r = place("field");
    down(r.x + 16, r.y + 16, 2);
    up(r.x + 16, r.y + 16);
    run();
    CHECK(field.anchor == 0 && field.cursor == 3);          // a double click takes the word
    down(r.x + 12, r.y + 16, 1);
    move(r.x + 700, r.y + 16);
    up(r.x + 700, r.y + 16);
    run();
    CHECK(field.anchor == 0 && field.cursor == 14);

    memset(clipboard, 'x', 599);
    key('V', MOD_CTRL);
    CHECK(strlen(field.text) == sizeof field.text - 1 && field.scroll > 0);
    key(KEY_HOME, 0);
    CHECK(field.scroll == 0);
    key(KEY_ESCAPE, 0);
    CHECK(input.focus == 0);
    type("ignored");
    CHECK(field.text[0] == 'x');
}

// ---------------------------------------------------------------- dialogs and scrolling

static struct { bool open; int below, yes; } dialog;
static void dialog_page(void) {
    dialog.below += ui_button("below", "Below", BUTTON_NORMAL, false);
    if (!dialog.open) return;
    if (ui_dialog("dialog", 400, "Sure?", "Text")) dialog.open = false;
    ui_dialog_buttons();
    if (ui_button("yes", "Yes", BUTTON_PRIMARY, false)) dialog.yes++;
    ui_end();
    ui_end();
}
static void test_dialog(void) {
    show(dialog_page);
    key(KEY_TAB, 0);
    dialog.open = true;
    ui_refresh();
    run();
    key(KEY_ENTER, 0);
    CHECK(dialog.below == 0);                               // the button below has lost the keyboard
    key(KEY_TAB, 0);
    CHECK(input.focus == ui_id("yes"));
    key(KEY_ENTER, 0);
    CHECK(dialog.yes == 1);
    Rect panel = place("dialog-panel");
    CHECK(panel.w == 400 && abs(panel.x * 2 + panel.w - WIDTH) <= 1 && abs(panel.y * 2 + panel.h - HEIGHT) <= 1);
    click(panel.x + 5, panel.y + 5);
    CHECK(dialog.open);
    click_on("below");
    CHECK(!dialog.open && dialog.below == 0);
    dialog.open = true;
    ui_refresh();
    run();
    key(KEY_ESCAPE, 0);
    CHECK(!dialog.open);
}

static int scrolled_clicks;
static void scroll_page(void) {
    ui_window_body();
    ui_content();
    ui_page("long", "Long page");
    ui_card("Rows");
    for (int i = 0; i < 40; i++) scrolled_clicks += ui_button_row(ui_fmt("row-%d", i), "Row", NO_HINT, "Press", BUTTON_NORMAL, false);
    ui_end();
    ui_end();
    ui_end();
    ui_end();
}
static float offset(void) { return scroll_area(ui_id("page-long"))->offset; }
static void test_scrolling(void) {
    show(scroll_page);
    wheel(300, 300, -1, 0);
    CHECK(offset() == 26);
    wheel(300, 300, 5, 0);
    CHECK(offset() == 0);
    wheel(300, 300, -1000, 0);
    const ScrollArea *s = scroll_area(ui_id("page-long"));
    CHECK(offset() == (float)(s->content - s->view) && s->content > 2000);
    click_on("row-39");
    CHECK(scrolled_clicks == 1);
    CHECK(input_find(ui_id("row-1"))->visible.h == 0);      // scrolled away: cannot be clicked
    input_focus(0);
    key(KEY_HOME, 0);
    CHECK(offset() == 0);
    key(KEY_PAGE_DOWN, 0);
    CHECK(offset() > 300);
    for (int i = 0; i < 35; i++) key(KEY_TAB, 0);
    const Hit *h = input_find(input.focus);
    CHECK(h && h->visible.h == h->at.h);                    // Tab brings what it reaches into view
    key(KEY_HOME, 0);

    move(400, 300);
    run();
    Rect thumb = scroll_thumb(place("page-long"), s);
    down(thumb.x + 2, thumb.y + 5, 1);
    move(thumb.x + 2, thumb.y + 5 + 100);
    up(thumb.x + 2, thumb.y + 105);
    run();
    CHECK(offset() > 300);
    CHECK(scrolled_clicks == 1);
}

// ---------------------------------------------------------------- the window

static bool maximized;
static void window_page(void) {
    ui_title_bar("Test", maximized);
    ui_monitor_tab("tab", "Monitor", NULL, palette->foam, true);
    ui_title_bar_right();
    ui_toolbar_button("rescan", ICON_REFRESH, "Rescan");
    ui_end();
}
static void test_window(void) {
    Edge edge;
    show(window_page);
    CHECK(ui_window_ask(&edge) == ASK_NOTHING);
    down(500, 20, 1);
    run();
    CHECK(ui_window_ask(&edge) == ASK_NOTHING);             // not before the mouse moves
    move(510, 24);
    run();
    CHECK(ui_window_ask(&edge) == ASK_MOVE);
    up(510, 24);
    move(530, 24);
    run();
    CHECK(ui_window_ask(&edge) == ASK_NOTHING);
    down(500, 20, 2);
    up(500, 20);
    run();
    CHECK(ui_window_ask(&edge) == ASK_MAXIMIZE);
    click_on("win-close");
    CHECK(ui_window_ask(&edge) == ASK_CLOSE);
    Rect r = ui_maximize_button();
    CHECK(r.w == 46 && r.x > 700);
#ifndef _WIN32
    move(1, 1);
    run();
    CHECK(ui_cursor() == CURSOR_RESIZE_NWSE);
    down(WIDTH - 2, 300, 1);
    run();
    CHECK(ui_window_ask(&edge) == ASK_RESIZE && edge == EDGE_RIGHT);
    up(WIDTH - 2, 300);
    run();
    maximized = true;
    ui_refresh();
    run();
    down(WIDTH - 2, 300, 1);
    run();
    CHECK(ui_window_ask(&edge) == ASK_NOTHING);
#endif
}

static void test_idle(void) {
    show(button_page);
    CHECK(ui_timeout() == -1);
    move(300, 500);
    move(301, 501);
    CHECK(ui_timeout() == -1);                              // moving over nothing is free
    Rect r = place("press");
    move(r.x + 5, r.y + 5);
    CHECK(ui_timeout() == 0);
    run();
    CHECK(painted > 0 && painted <= 2 && ui_cursor() == CURSOR_HAND);
    move(r.x + 6, r.y + 6);
    CHECK(ui_timeout() == -1);
    ui_refresh();
    run();
    CHECK(painted == 0);                                    // nothing looks different, so nothing is presented
    ui_repaint();
    run();
    CHECK(painted == 1);
    ui_wake_after(1000);
    CHECK(ui_timeout() > 900 && ui_timeout() <= 1000);
}

// Anything may happen in any order.
static void everything_page(void) {
    window_page();
    button_page();
    slider_page();
    choice_page();
    field_page();
    scroll_page();
    dialog_page();
    if (buttons.presses % 3 == 1) dialog.open = true;
    ui_toast("toast", "Done", false, "Undo", 20);
}
static void test_random_events(void) {
    show(everything_page);
    srand(7);
    static const int keys[] = {KEY_TAB, KEY_ENTER, KEY_SPACE, KEY_ESCAPE, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME,
                               KEY_END, KEY_PAGE_DOWN,
                               KEY_BACKSPACE, KEY_DELETE, 'A', 'C', 'V', 'X'};
    for (int i = 0; i < 4000; i++) {
        int x = rand() % (WIDTH + 20) - 10, y = rand() % (HEIGHT + 20) - 10;
        switch (rand() % 9) {
        case 0: down(x, y, 1 + rand() % 3); break;
        case 1: up(x, y); break;
        case 2: send((Event){.kind = EV_WHEEL, .dy = (float)(rand() % 7 - 3)}); break;
        case 3: case 4: send((Event){.kind = EV_KEY_DOWN, .key = keys[(size_t)rand() % COUNT(keys)],
                                     .mods = (u8)(rand() % 3 ? 0 : rand() % 8)}); break;
        case 5: send((Event){.kind = EV_TEXT, .text = "é日"}); break;
        case 6: send((Event){.kind = rand() % 2 ? EV_MOUSE_LEAVE : EV_BLUR}); break;
        default: move(x, y);
        }
        if (rand() % 3 == 0) run();
    }
    run();
}

// A program that is busy for a while: a touchpad's many small turns may not push out what comes after them.
static void test_event_queue(void) {
    static EventQueue q;
    Event e;
    for (int i = 0; i < 1000; i++) {
        queue_push(&q, (Event){.kind = EV_WHEEL, .dy = 0.25f});
        queue_push(&q, (Event){.kind = EV_STATE});
    }
    queue_push(&q, (Event){.kind = EV_MOUSE_UP});
    queue_push(&q, (Event){.kind = EV_QUIT});
    CHECK(queue_have(&q, EV_MOUSE_UP) && queue_have(&q, EV_QUIT));
    float turned = 0;
    while (queue_pop(&q, &e)) if (e.kind == EV_WHEEL) turned += e.dy;
    CHECK(turned == 250);
}

int main(void) {
    test_event_queue();
    theme_apply(THEME_ROSE_PINE, LINE_UNKNOWN);
    Err err;
    if (!ui_start(&err)) {
        printf("no fonts on this system: nothing was tested (%s)\n", err.msg);
        return 0;
    }
    test_buttons();
    test_slider();
    test_choices();
    test_field();
    test_dialog();
    test_scrolling();
    test_window();
    test_idle();
    test_random_events();
    ui_stop();
    if (!failures) printf("ui: all passed\n");
    return failures != 0;
}
