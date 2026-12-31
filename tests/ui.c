// What the widgets do when they are clicked, dragged and typed into. Events are made here and the
// picture goes to plain memory.
#include "check.h"
#include "base/error.h"
#include "base/text.h"
#include "desktop/desktop.h"
#include "desktop/clipboard.h"
#include "ui/run.h"
#include "ui/shell.h"
#include "ui/ui_state.h" // to look at what is where
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 900, HEIGHT = 600 };
static Ui *ui;
static u32 pixels[WIDTH * HEIGHT];
static char clipboard[600];

char *clipboard_get(Arena *a) {
    return clipboard[0] ? str_dup(a, clipboard) : NULL;
}
void clipboard_set(const char *text) {
    copy_text(clipboard, sizeof clipboard, text);
}

// ---- driving it

static void (*page)(void);
static size_t painted; // rectangles changed since the last event

static int run(void) {
    int frames = 0;
    painted = 0;
    while (ui_needs_frame(ui) && frames < 50) {
        ui_frame_begin(ui, WIDTH, HEIGHT, 1);
        page();
        painted += ui_frame_end(ui, pixels, WIDTH).count;
        frames++;
    }
    CHECK(frames < 50); // it has to come to rest
    return frames;
}
static void show(void (*what)(void)) {
    Err err;
    ui_free(ui);
    ui = ui_new(&err);
    if (!ui) {
        printf("cannot start: %s\n", err.msg);
        exit(1);
    }
    page = what;
    run();
}

static void send(DesktopEvent e) {
    ui_event(ui, &e);
}
static void move(int x, int y) {
    send((DesktopEvent){.kind = EV_MOUSE_MOVE, .mouse = {.x = x, .y = y}});
}
static void down(int x, int y, int clicks) {
    send((DesktopEvent){.kind = EV_MOUSE_DOWN, .mouse = {x, y, MOUSE_LEFT, clicks}});
}
static void up(int x, int y) {
    send((DesktopEvent){.kind = EV_MOUSE_UP, .mouse = {x, y, MOUSE_LEFT, 1}});
}
static void click(int x, int y) {
    down(x, y, 1);
    up(x, y);
    run();
}
static void wheel(int x, int y, float dy, u8 mods) {
    move(x, y);
    send((DesktopEvent){.kind = EV_WHEEL, .wheel = {.dy = dy, .mods = mods}});
    run();
}
static void key(int code, u8 mods) {
    send((DesktopEvent){.kind = EV_KEY_DOWN, .key = {.code = code, .mods = mods}});
    run();
}
static void held_key(int code) { // what comes again and again while a key stays down
    send((DesktopEvent){.kind = EV_KEY_DOWN, .key = {.code = code, .repeat = true}});
    run();
}
static void type(const char *text) {
    DesktopEvent e = {.kind = EV_TEXT};
    copy_text(e.text, sizeof e.text, text);
    send(e);
    run();
}

static Rect place(const char *id) {
    const Hit *h = hits_find(&ui->hits, ui_id(ui, id));
    if (!h) printf("nothing on screen has the id %s\n", id);
    CHECK(h != NULL);
    return h ? h->at : (Rect){-100, -100, 1, 1};
}
static void click_on(const char *id) {
    Rect r = place(id);
    click(r.x + r.w / 2, r.y + r.h / 2);
}

// ---- buttons and switches

static struct {
    int presses, disabled;
    bool on;
} buttons;
static void button_page(void) {
    ui_card(ui, "Buttons");
    buttons.presses += ui_button_row(ui, "press", "Press", NO_HINT, "Press", BUTTON_NORMAL, false);
    buttons.disabled += ui_button_row(ui, "off", "Off", NO_HINT, "Off", BUTTON_NORMAL, true);
    ui_switch_row(ui, "switch", "Switch", NO_HINT, &buttons.on, false);
    ui_end(ui);
}
static void test_buttons(void) {
    show(button_page);
    click_on("press");
    CHECK(buttons.presses == 1);
    CHECK(hits_find(&ui->hits, ui_id(ui, "off")) == NULL);
    Rect r = place("press");
    down(r.x + 3, r.y + 3, 1); // two quick clicks before any frame
    up(r.x + 3, r.y + 3);
    down(r.x + 3, r.y + 3, 2);
    up(r.x + 3, r.y + 3);
    run();
    CHECK(buttons.presses == 3);
    down(r.x + 3, r.y + 3, 1); // changed their mind
    up(r.x - 60, r.y + 3);
    run();
    CHECK(buttons.presses == 3);
    click_on("switch");
    CHECK(buttons.on);
    click_on("switch");
    CHECK(!buttons.on);
    CHECK(buttons.disabled == 0);

    key(KEY_TAB, 0);
    CHECK(ui->input.focus == ui_id(ui, "press") || ui->input.focus == ui_id(ui, "switch"));
    show(button_page);
    key(KEY_TAB, 0);
    key(KEY_SPACE, 0);
    held_key(KEY_SPACE);
    held_key(KEY_ENTER);
    CHECK(buttons.presses == 4);
    held_key(KEY_TAB); // the other keys do repeat
    CHECK(ui->input.focus == ui_id(ui, "switch"));
    key(KEY_ENTER, 0);
    CHECK(buttons.on);
    key(KEY_TAB, 0);
    CHECK(ui->input.focus == ui_id(ui, "press"));
    key(KEY_TAB, MOD_SHIFT);
    CHECK(ui->input.focus == ui_id(ui, "switch"));
}

// ---- sliders

static struct {
    int value, changes;
    bool refuse;
} slider;
static void slider_page(void) {
    ui_card(ui, "Slider");
    int value = slider.value;
    bool changed = ui_slider_row(ui, "slider", "Slider", NO_HINT, &value, 100, NULL, false);
    ui_end(ui);
    if (!changed) return;
    slider.changes++;
    if (!slider.refuse) slider.value = value;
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
    for (int x = 0; x <= 300; x += 10)
        move(r.x + r.w / 2 + x, y + 200);
    run();
    CHECK(slider.value == 100); // follows far outside
    move(r.x - 500, y);
    up(r.x - 500, y);
    run();
    CHECK(slider.value == 0);
    move(r.x + r.w / 2, y);
    run();
    CHECK(slider.value == 0); // the button is up again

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
    CHECK(slider.value == 4); // three small moves of a touchpad make one step

    key(KEY_RIGHT, 0);
    key(KEY_UP, 0);
    key(KEY_LEFT, 0);
    CHECK(slider.value == 5);
    key(KEY_RIGHT, MOD_SHIFT);
    CHECK(slider.value == 10);
    key(KEY_END, 0);
    CHECK(slider.value == 100);

    slider.refuse = true; // a page that keeps the old value must not make it spin
    slider.changes = 0;
    down(r.x + 50, y, 1);
    run();
    CHECK(slider.changes == 1);
    up(r.x + 50, y);
    run();
    slider.refuse = false;
}

// ---- choices and menus

static const Option fruits[] = {{0, "Apple"},      {1, "Banana"},    {2, "Cherry"}, {3, "Date"},
                                {4, "Elderberry"}, {5, "Fig"},       {6, "Grape"},  {7, "Honeydew"},
                                {8, "Imbe"},       {9, "Jackfruit"}, {10, "Kiwi"},  {11, "Lemon"},
                                {12, "Mango"}};
static struct {
    int segment, choice, below;
} choices;
static void choice_page(void) {
    ui_card(ui, "Choices");
    ui_segmented_row(ui, "segment", "One of three", NO_HINT, (Options){fruits, 3}, &choices.segment,
                     false);
    ui_dropdown_row(ui, "drop", "One of many", NO_HINT, OPTIONS(fruits), &choices.choice, NULL,
                    false);
    ui_end(ui);
    choices.below += ui_button(ui, "below", "A wide button below the menu", BUTTON_NORMAL, false);
}
static void test_choices(void) {
    choices.choice = -1;
    show(choice_page);
    click_on("segment-2");
    CHECK(choices.segment == 2);
    click_on("drop");
    CHECK(ui->menu.open == ui_id(ui, "drop"));
    click_on("drop-option-1");
    CHECK(choices.choice == 1 && !ui->menu.open);
    click_on("drop");
    click_on("drop");
    CHECK(!ui->menu.open && choices.choice == 1);
    click_on("drop");
    click_on("segment-0"); // a click beside the menu closes it and still counts
    CHECK(!ui->menu.open && choices.segment == 0);
    click_on("drop");
    key(KEY_ESCAPE, 0);
    CHECK(!ui->menu.open);

    key(KEY_DOWN, 0); // the trigger still has the keyboard
    CHECK(ui->menu.open != 0);
    for (int i = 0; i < 20; i++)
        key(KEY_DOWN, 0);
    Rect menu = place("drop-menu"), last = place("drop-option-12");
    CHECK(last.y >= menu.y && last.y + last.h <= menu.y + menu.h); // it scrolled along
    key(KEY_ENTER, 0);
    CHECK(choices.choice == 12 && !ui->menu.open);

    click_on("drop");
    menu = place("drop-menu");
    CHECK(menu.h == 320);
    wheel(menu.x + 20, menu.y + 20, 30, 0);
    CHECK(place("drop-option-0").y > menu.y);
    wheel(menu.x + 20, menu.y + 20, -1, 0);
    CHECK(place("drop-option-0").y < menu.y);
    click(menu.x + menu.w / 2, menu.y + menu.h - 10);
    CHECK(choices.choice >= 8 && !ui->menu.open && choices.below == 0);
    click_on("drop");
    key(KEY_TAB, 0);
    CHECK(!ui->menu.open);
}

// ---- text field

static TextField field;
static int entered;
static void field_page(void) {
    ui_hbox_fill(ui, 8);
    entered += ui_text_field(ui, "field", &field, "Type here", false);
    ui_button(ui, "other", "Other", BUTTON_NORMAL, false);
    ui_end(ui);
}
static bool text_is(const char *s) {
    return str_eq(field.text, s);
}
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
    CHECK(field.cursor == 14 && field.anchor == 14); // leaves the selection at its right end

    Rect r = place("field");
    down(r.x + 16, r.y + 16, 2);
    up(r.x + 16, r.y + 16);
    run();
    CHECK(field.anchor == 0 && field.cursor == 3); // a double click takes the word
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
    CHECK(ui->input.focus == 0);
    type("ignored");
    CHECK(field.text[0] == 'x');
}

// ---- dialogs and scrolling

static struct {
    bool open;
    int below, yes;
} dialog;
static void dialog_page(void) {
    dialog.below += ui_button(ui, "below", "Below", BUTTON_NORMAL, false);
    if (!dialog.open) return;
    if (ui_dialog(ui, "dialog", 400, "Sure?", "Text")) dialog.open = false;
    ui_dialog_buttons(ui);
    if (ui_button(ui, "yes", "Yes", BUTTON_PRIMARY, false)) dialog.yes++;
    ui_end(ui);
    ui_end(ui);
}
static void test_dialog(void) {
    show(dialog_page);
    key(KEY_TAB, 0);
    dialog.open = true;
    ui_refresh(ui);
    run();
    key(KEY_ENTER, 0);
    CHECK(dialog.below == 0); // the button below has lost the keyboard
    key(KEY_TAB, 0);
    CHECK(ui->input.focus == ui_id(ui, "yes"));
    key(KEY_ENTER, 0);
    CHECK(dialog.yes == 1);
    Rect panel = place("dialog-panel");
    CHECK(panel.w == 400 && abs(panel.x * 2 + panel.w - WIDTH) <= 1
          && abs(panel.y * 2 + panel.h - HEIGHT) <= 1);
    click(panel.x + 5, panel.y + 5);
    CHECK(dialog.open);
    click_on("below");
    CHECK(!dialog.open && dialog.below == 0);
    dialog.open = true;
    ui_refresh(ui);
    run();
    key(KEY_ESCAPE, 0);
    CHECK(!dialog.open);
}

static int scrolled_clicks;
static void scroll_page(void) {
    ui_window_body(ui);
    ui_content(ui);
    ui_page(ui, "long", "Long page");
    ui_card(ui, "Rows");
    for (int i = 0; i < 40; i++)
        scrolled_clicks += ui_button_row(ui, ui_fmt(ui, "row-%d", i), "Row", NO_HINT, "Press",
                                         BUTTON_NORMAL, false);
    ui_end(ui);
    ui_end(ui);
    ui_end(ui);
    ui_end(ui);
}
static float offset(void) {
    return scroll_area(&ui->scrolling, ui_id(ui, "page-long"))->offset;
}
static void test_scrolling(void) {
    show(scroll_page);
    wheel(300, 300, -1, 0);
    CHECK(offset() == 26);
    wheel(300, 300, 5, 0);
    CHECK(offset() == 0);
    wheel(300, 300, -1000, 0);
    const ScrollArea *s = scroll_area(&ui->scrolling, ui_id(ui, "page-long"));
    CHECK(offset() == (float)(s->content - s->view) && s->content > 2000);
    click_on("row-39");
    CHECK(scrolled_clicks == 1);
    CHECK(hits_find(&ui->hits, ui_id(ui, "row-1"))->visible.h
          == 0); // scrolled away: cannot be clicked
    input_focus(&ui->input, 0);
    key(KEY_HOME, 0);
    CHECK(offset() == 0);
    key(KEY_PAGE_DOWN, 0);
    CHECK(offset() > 300);
    for (int i = 0; i < 35; i++)
        key(KEY_TAB, 0);
    const Hit *h = hits_find(&ui->hits, ui->input.focus);
    CHECK(h && h->visible.h == h->at.h); // Tab brings what it reaches into view
    key(KEY_HOME, 0);

    move(400, 300);
    run();
    Rect thumb = scroll_bar_handle(s, place("page-long"), 1);
    down(thumb.x + 2, thumb.y + 5, 1);
    move(thumb.x + 2, thumb.y + 5 + 100);
    up(thumb.x + 2, thumb.y + 105);
    run();
    CHECK(offset() > 300);
    CHECK(scrolled_clicks == 1);
}

// ---- a page with very many controls

static int crowd_yes;
static void crowded_page(void) {
    ui_page(ui, "crowd", NULL);
    ui_hbox_wrap(ui, 2);
    for (int i = 0; i < 1500; i++) {
        ui_push_index(ui, i);
        ui_swatch(ui, "one", ui_colors(ui)->foam, false);
        ui_pop_index(ui);
    }
    ui_end(ui);
    ui_end(ui);
    ui_dialog(ui, "dialog", 400, "Sure?", "Text");
    ui_dialog_buttons(ui);
    crowd_yes += ui_button(ui, "yes", "Yes", BUTTON_PRIMARY, false);
    ui_end(ui);
    ui_end(ui);
}
static void test_many_controls(void) {
    show(crowded_page);
    CHECK(ui->hits.count > 1500);
    click_on("yes"); // drawn last
    CHECK(crowd_yes == 1);
}

// ---- the window

static bool maximized;
static void window_page(void) {
    ui_title_bar(ui, "Test", maximized);
    ui_monitor_tab(ui, "tab", "Monitor", NULL, ui_colors(ui)->foam, true);
    ui_title_bar_right(ui);
    ui_toolbar_button(ui, "rescan", ICON_REFRESH, "Rescan");
    ui_end(ui);
}
static void test_window(void) {
    show(window_page);
    CHECK(ui_window_ask(ui).kind == ASK_NOTHING);
    down(500, 20, 1);
    run();
    CHECK(ui_window_ask(ui).kind == ASK_NOTHING); // not before the mouse moves
    move(510, 24);
    run();
    CHECK(ui_window_ask(ui).kind == ASK_MOVE);
    up(510, 24);
    move(530, 24);
    run();
    CHECK(ui_window_ask(ui).kind == ASK_NOTHING);
    down(500, 20, 2);
    up(500, 20);
    run();
    CHECK(ui_window_ask(ui).kind == ASK_MAXIMIZE);
    click_on("win-close");
    CHECK(ui_window_ask(ui).kind == ASK_CLOSE);
    Rect r = ui_maximize_button(ui);
    CHECK(r.w == 46 && r.x > 700);
#ifndef _WIN32
    move(1, 1);
    run();
    CHECK(ui_cursor(ui) == CURSOR_RESIZE_NWSE);
    down(WIDTH - 2, 300, 1);
    run();
    CHECK(ui_window_ask(ui).edge == EDGE_RIGHT);
    up(WIDTH - 2, 300);
    run();
    maximized = true;
    ui_refresh(ui);
    run();
    down(WIDTH - 2, 300, 1);
    run();
    CHECK(ui_window_ask(ui).kind == ASK_NOTHING);
#endif
}

static void test_idle(void) {
    show(button_page);
    CHECK(!ui_needs_frame(ui));
    move(300, 500);
    move(301, 501);
    CHECK(!ui_needs_frame(ui)); // moving over nothing is free
    Rect r = place("press");
    move(r.x + 5, r.y + 5);
    CHECK(ui_needs_frame(ui));
    run();
    CHECK(painted > 0 && painted <= 2 && ui_cursor(ui) == CURSOR_HAND);
    move(r.x + 6, r.y + 6);
    CHECK(!ui_needs_frame(ui));
    ui_refresh(ui);
    run();
    CHECK(painted == 0); // nothing looks different, so nothing is presented
    ui_repaint(ui);
    run();
    CHECK(painted == 1);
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
    ui_toast(ui, "toast", "Done", false, "Undo", 20);
}
static void test_random_events(void) {
    show(everything_page);
    srand(7);
    static const int keys[] = {
        KEY_TAB,   KEY_ENTER, KEY_SPACE, KEY_ESCAPE,    KEY_UP,        KEY_DOWN,   KEY_LEFT,
        KEY_RIGHT, KEY_HOME,  KEY_END,   KEY_PAGE_DOWN, KEY_BACKSPACE, KEY_DELETE, 'A',
        'C',       'V',       'X'};
    for (int i = 0; i < 4000; i++) {
        int x = rand() % (WIDTH + 20) - 10, y = rand() % (HEIGHT + 20) - 10;
        switch (rand() % 9) {
        case 0: down(x, y, 1 + rand() % 3); break;
        case 1: up(x, y); break;
        case 2:
            send((DesktopEvent){.kind = EV_WHEEL, .wheel = {.dy = (float)(rand() % 7 - 3)}});
            break;
        case 3:
        case 4:
            send((DesktopEvent){.kind = EV_KEY_DOWN,
                                .key = {.code = keys[(size_t)rand() % COUNT(keys)],
                                        .mods = (u8)(rand() % 3 ? 0 : rand() % 8)}});
            break;
        case 5: send((DesktopEvent){.kind = EV_TEXT, .text = "é日"}); break;
        case 6: send((DesktopEvent){.kind = rand() % 2 ? EV_MOUSE_LEAVE : EV_BLUR}); break;
        default: move(x, y);
        }
        if (rand() % 3 == 0) run();
    }
    run();
}

// A program that is busy for a while: a touchpad's many small turns may not push out what comes
// after them.
static void test_event_queue(void) {
    static EventQueue q;
    DesktopEvent e;
    for (int i = 0; i < 1000; i++) {
        queue_push(&q, (DesktopEvent){.kind = EV_WHEEL, .wheel = {.dy = 0.25f}});
        queue_push(&q, (DesktopEvent){.kind = EV_STATE});
    }
    queue_push(&q, (DesktopEvent){.kind = EV_MOUSE_UP});
    queue_push(&q, (DesktopEvent){.kind = EV_QUIT});
    CHECK(queue_have(&q, EV_MOUSE_UP) && queue_have(&q, EV_QUIT));
    float turned = 0;
    while (queue_pop(&q, &e))
        if (e.kind == EV_WHEEL) turned += e.wheel.dy;
    CHECK(turned == 250);
}

// ---- the example of ui.h

typedef struct {
    bool autostart;
    int idle_minutes, idle_level;
    int kept, reverted;
} Behaviour;
static Behaviour behaviour = {.idle_level = 10};

static void behaviour_page(void) {
    static const Option minutes[] = {{0, "Off"}, {5, "5m"}, {10, "10m"}};
    Behaviour *b = &behaviour;

    ui_card(ui, "Behavior & Power");
    ui_switch_row(ui, "autostart", "Launch at login", NO_HINT, &b->autostart, false);
    ui_segmented_row(ui, "idle", "Idle dimming", hint("Dims screens while you are away."),
                     OPTIONS(minutes), &b->idle_minutes, false);
    ui_slider_row(ui, "level", "Brightness while idle", NO_HINT, &b->idle_level, 50, NULL,
                  b->idle_minutes == 0);

    ui_row(ui, "Saved behaviour", hint("Goes back to how it was at the start."));
    ui_hbox(ui, 6);
    if (ui_button(ui, "keep", "Keep", BUTTON_PRIMARY, false)) b->kept++;
    if (ui_button(ui, "revert", "Revert", BUTTON_DANGER, false)) b->reverted++;
    ui_end(ui); // the box around the buttons
    ui_end(ui); // the row
    ui_end(ui); // the card
}
static void test_example(void) {
    show(behaviour_page);
    CHECK(hits_find(&ui->hits, ui_id(ui, "level")) == NULL); // out of reach
    click_on("autostart");
    click_on("idle-5");
    CHECK(behaviour.autostart && behaviour.idle_minutes == 5);
    Rect level = place("level");
    click(level.x + level.w - 8, level.y + level.h / 2);
    CHECK(behaviour.idle_level == 50);
    click_on("keep");
    click_on("revert");
    CHECK(behaviour.kept == 1 && behaviour.reverted == 1);
}

// ---- several at once

// Nothing may be shared: what is open, focused or typed in one leaves the other alone.
static void test_two_at_once(void) {
    choices.choice = -1;
    show(choice_page);
    Ui *first = ui;
    ui = NULL;
    show(choice_page);
    Ui *second = ui;
    click_on("drop");
    CHECK(second->menu.open && !first->menu.open && !ui_needs_frame(first));
    CHECK(!first->input.focus);

    ui = first;
    ui_set_palette(first, PALETTE_ROSE_PINE_LIGHT);
    CHECK(ui_colors(first) != ui_colors(second));
    click_on("segment-1");
    CHECK(choices.segment == 1 && second->menu.open);
    ui_free(first);

    ui = second;
    click_on("drop-option-4");
    CHECK(choices.choice == 4 && !second->menu.open);
}

int main(void) {
    test_event_queue();
    Err err;
    ui = ui_new(&err);
    if (!ui) {
        printf("no fonts on this system: nothing was tested (%s)\n", err.msg);
        return 0;
    }
    test_example();
    test_buttons();
    test_slider();
    test_choices();
    test_field();
    test_dialog();
    test_scrolling();
    test_many_controls();
    test_window();
    test_idle();
    test_random_events();
    test_two_at_once();
    ui_free(ui);
    if (!failures) printf("ui: all passed\n");
    return failures != 0;
}
