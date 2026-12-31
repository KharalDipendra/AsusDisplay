// What each keyboard shortcut does to a monitor.
#include "desk_stand_in.h"
#include "service/shortcut_actions.h"

static ShortcutActions actions;
static Arena arena;
#define EXPECT(want) CHECK_TEXT(take_notes(&arena), want)

// Lists only some of the choices for the inputs, the counter and Shadow Boost, and all of the
// layouts.
#define CAPS                                                                                      \
    "(model(XG27ACDMS)vcp(10 12 60(0F 11 12) 87 E1 E3(00 02 03) E5(00 01 02) EA(00 01 02) EB EF " \
    "F3(01 02 03) F4))"

static void begin(void) {
    open_desk();
    add_monitor("a", "XG27ACDMS", CAPS,
                "10=50/100 12=98/100 60=0x12/0 E1=0/1 E3=0/9 E5=2/3 EA=2/2 EB=0/1 EF=177/535 "
                "F3=1/3 F4=0/9");
    add_monitor("b", "PG27UQ", "(model(PG27UQ)vcp(10))", "10=50/100");
    actions = (ShortcutActions){.menu_is_open_on = NO_MONITOR};
}
static void press(ShortcutId id) {
    shortcut_carry_out(&actions, &desk, id, 0);
}

static void test_steps(void) {
    begin();
    press(SHORTCUT_BRIGHTNESS_UP);
    press(SHORTCUT_BRIGHTNESS_DOWN);
    press(SHORTCUT_BRIGHTNESS_DOWN);
    press(SHORTCUT_CONTRAST_UP);
    EXPECT("set 0 brightness +5; set 0 brightness -5; set 0 brightness -5; set 0 contrast +5; ");
    CHECK(value_of(0, VCP_BRIGHTNESS) == 45 && value_of(0, VCP_CONTRAST) == 100);
    clear_desk();
}

// Every shortcut that needs something this monitor does not have leaves it alone and says nothing.
static void test_missing_settings(void) {
    begin();
    for (int id = 0; id < SHORTCUT_COUNT; id++) {
        bool is_there = id == SHORTCUT_BRIGHTNESS_UP || id == SHORTCUT_BRIGHTNESS_DOWN;
        if (!is_there && id != SHORTCUT_MENU_REMOTE)
            shortcut_carry_out(&actions, &desk, (ShortcutId)id, 1);
        shortcut_carry_out(&actions, &desk, (ShortcutId)id, 7);
        shortcut_carry_out(&actions, &desk, (ShortcutId)id, NO_MONITOR);
    }
    EXPECT("");
    clear_desk();
}

static void test_choices(void) {
    begin();
    press(SHORTCUT_NEXT_INPUT); // from the last one back to the first
    press(SHORTCUT_NEXT_INPUT);
    EXPECT("set 0 input 15; set 0 input 17; ");
    press(SHORTCUT_SHADOW_BOOST_UP);
    press(SHORTCUT_SHADOW_BOOST_DOWN);
    CHECK_TEXT(take_notes(&arena), "set 0 shadow-boost 2; set 0 shadow-boost 1; ");
    press(SHORTCUT_FPS_COUNTER);
    press(SHORTCUT_FPS_COUNTER);
    EXPECT("set 0 fps-counter 0; set 0 fps-counter 1; ");
    press(SHORTCUT_CROSSHAIR); // the first one that it lists
    press(SHORTCUT_CROSSHAIR);
    EXPECT("set 0 crosshair 2; set 0 crosshair 0; ");
    wires[0].values[VCP_CROSSHAIR].current = 3; // chosen with the buttons of the monitor
    press(SHORTCUT_CROSSHAIR);
    EXPECT("set 0 crosshair 0; ");
    clear_desk();
}

static void test_two_values(void) {
    begin();
    press(SHORTCUT_KVM);
    press(SHORTCUT_KVM);
    press(SHORTCUT_KVM_USB);
    press(SHORTCUT_KVM_USB);
    press(SHORTCUT_KVM);
    EXPECT("set 0 kvm 2; set 0 kvm 1; set 0 kvm 2; set 0 kvm 3; set 0 kvm 1; ");
    press(SHORTCUT_POWER_SAVING);
    press(SHORTCUT_POWER_SAVING);
    EXPECT("set 0 power-saving 1; set 0 power-saving 0; ");
    clear_desk();
}

// A bit among others on some monitors, a code of its own on others.
static void test_ascr(void) {
    begin();
    add_monitor("c", "XG27AQ", "(model(XG27AQ)vcp(10 EF FD(0003)))", "EF=177/535 FD=1/3");
    shortcut_carry_out(&actions, &desk, SHORTCUT_ASCR, 2);
    CHECK(value_of(2, VCP_SWITCHES) == 3);
    shortcut_carry_out(&actions, &desk, SHORTCUT_ASCR, 2);
    CHECK(value_of(2, VCP_SWITCHES) == 1);
    EXPECT("set 2 ascr 1; set 2 ascr 0; ");
    clear_desk();
}

static void choose_layout(i32 layout) {
    Edit edit = {.id = SETTING_PIP_LAYOUT, .kind = EDIT_SET, .amount = layout};
    size_t reads = wires[0].reads;
    shortcut_notice_edit(&actions, &desk, 0, edit);
    CHECK(wires[0].reads == reads); // the monitor is not asked for it
    monitor_edit(&monitors[0], edit, NULL, NULL);
}
static void choose_with_buttons(u16 layout) {
    wires[0].values[VCP_PIP_LAYOUT].current = layout;
}
// As when the app reads the settings.
static void read_layout(void) {
    Vcp unused;
    monitor_read_code(&monitors[0], VCP_PIP_LAYOUT, &unused, NULL);
}
static void test_pip(void) {
    begin();
    press(SHORTCUT_PIP);
    press(SHORTCUT_PIP);
    EXPECT("set 0 pip-mode 1; set 0 pip-mode 0; ");
    choose_with_buttons(5);
    press(SHORTCUT_PIP);
    press(SHORTCUT_PIP);
    EXPECT("set 0 pip-mode 0; set 0 pip-mode 5; ");
    choose_layout(3); // in the window of the app
    choose_layout(0);
    press(SHORTCUT_PIP);
    EXPECT("set 0 pip-mode 3; ");
    choose_with_buttons(2);
    read_layout();
    choose_layout(0);
    press(SHORTCUT_PIP);
    EXPECT("set 0 pip-mode 2; ");
    choose_with_buttons(4);
    read_layout();
    choose_with_buttons(0); // which the program does not know until the shortcut asks
    press(SHORTCUT_PIP);
    EXPECT("set 0 pip-mode 4; ");
    // A step is no layout.
    shortcut_notice_edit(&actions, &desk, 0,
                         (Edit){.id = SETTING_PIP_LAYOUT, .kind = EDIT_STEP, .amount = 1});
    CHECK(actions.last_pip_layout == 4);
    clear_desk();
}

static u16 menu_key_of(MonitorHandle h) {
    return value_of(h, VCP_OSD_KEYS);
}
static void press_menu_shortcut(MonitorHandle h) {
    shortcut_carry_out(&actions, &desk, SHORTCUT_MENU_REMOTE, h);
}
static void begin_with_two_menus(void) {
    begin();
    add_monitor("c", "XG27ACDMS", CAPS, "10=50/100 EB=0/1 EF=177/535");
}

static void test_menu(void) {
    begin_with_two_menus();
    press_menu_shortcut(0);
    CHECK(menu_key_of(0) == MENU_OPEN);
    EXPECT("menu keys on; ");
    press_menu_shortcut(2); // open on one at most
    CHECK(menu_key_of(0) == MENU_CLOSE && menu_key_of(2) == MENU_OPEN);
    EXPECT("menu keys off; menu keys on; ");
    press_menu_shortcut(2);
    CHECK(menu_key_of(2) == MENU_CLOSE);
    EXPECT("menu keys off; ");
    clear_desk();
}

// They go to the menu that is open, whatever the person looks at in the app.
static void test_keys_of_the_menu(void) {
    begin_with_two_menus();
    menu_press(&actions, &desk, MENU_LEFT);
    CHECK(menu_key_of(0) == MENU_LEFT); // the one on screen: it was opened with its own buttons
    press_menu_shortcut(2);
    menu_press(&actions, &desk, MENU_DOWN);
    CHECK(menu_key_of(0) == MENU_LEFT && menu_key_of(2) == MENU_DOWN);
    EXPECT("menu keys on; ");
    menu_press(&actions, &desk, MENU_CLOSE); // from the dial
    menu_press(&actions, &desk, MENU_ENTER);
    CHECK(menu_key_of(0) == MENU_ENTER && menu_key_of(2) == MENU_CLOSE);
    EXPECT("menu keys off; ");
    clear_desk();
}

static void test_menu_by_gamepad(void) {
    begin_with_two_menus();
    menu_toggle(&actions, &desk);
    CHECK(menu_key_of(0) == MENU_OPEN);
    EXPECT(""); // the keyboard is not needed
    desk.shown = 2;
    menu_toggle(&actions, &desk);
    CHECK(menu_key_of(0) == MENU_CLOSE && !menu_key_of(2));
    press_menu_shortcut(2);
    menu_toggle(&actions, &desk);
    CHECK(menu_key_of(2) == MENU_CLOSE);
    EXPECT("menu keys off; menu keys on; menu keys off; ");
    menu_toggle(&actions, &desk);
    press_menu_shortcut(2); // closes it as well
    CHECK(menu_key_of(2) == MENU_CLOSE && actions.menu_is_open_on == NO_MONITOR);
    clear_desk();
}

static void test_menu_goes_with_its_monitor(void) {
    begin_with_two_menus();
    press_menu_shortcut(2);
    menu_check_monitor(&actions, &desk);
    EXPECT("menu keys on; ");
    unplug_last_monitor();
    menu_check_monitor(&actions, &desk);
    menu_check_monitor(&actions, &desk);
    EXPECT("menu keys off; ");
    plug_last_monitor_in();
    menu_press(&actions, &desk, MENU_UP);
    CHECK(menu_key_of(0) == MENU_UP);
    clear_desk();
}

// Nothing opens, so no keys are taken from other programs.
static void test_menu_that_does_not_open(void) {
    begin();
    wires[0].is_silent = true;
    press_menu_shortcut(0);
    EXPECT("error OSD command failed: the monitor refused; ");
    press_menu_shortcut(9);
    EXPECT("");
    // In this layout the code of the menu keys is another setting.
    MonitorHandle other = add_monitor("old", "ROG XG27UQ",
                                      "(vcp(10 DC(03 0B 0D 0E 11 12 13 14) EB(00 01) EC(00 01) "
                                      "EF(00 01 02 03)))",
                                      "10=50/100 DC=0x0D/0x20 EB=0/1 EF=0/3");
    press_menu_shortcut(other);
    CHECK(!menu_key_of(other) && actions.menu_is_open_on == NO_MONITOR);
    EXPECT("error OSD command failed: this monitor has no on-screen menu remote; ");
    clear_desk();
}

int main(void) {
    test_steps();
    test_missing_settings();
    test_choices();
    test_two_values();
    test_ascr();
    test_pip();
    test_menu();
    test_keys_of_the_menu();
    test_menu_by_gamepad();
    test_menu_goes_with_its_monitor();
    test_menu_that_does_not_open();
    arena_release(&arena);
    return failures != 0;
}
