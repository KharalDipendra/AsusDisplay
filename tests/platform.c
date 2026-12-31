// What the program asks the desktop for: displays, rotation, HDR, themes and colour profiles, on
// stand-ins for the desktop's own tools.
#include "check.h"
#include "monitor/reading.h"
#include "system/displays.h"
#include "system/icc.h"
#include "system/theme.h"
#ifndef _WIN32
#include <sys/stat.h>
#endif

static Arena g_arena;
// For a loop over cases: says which one.
#define CHECK_CASE(ok, name) check(__FILE__, __LINE__, ok, name)

// ---- the monitor's own word for how it is turned

static void test_orientation(void) {
    static const struct {
        u16 raw;
        int degrees;
    } known[] = {{1, 0},      {2, 90},   {3, 180},    {4, 270},
                 {0xF0, 270}, {0xF1, 0}, {0xF2, 180}, {0xF3, 90}};
    for (u32 raw = 0; raw <= UINT16_MAX; raw++) {
        int expected = -1;
        for (size_t i = 0; i < COUNT(known); i++)
            if (known[i].raw == (raw & 0xFF)) expected = known[i].degrees;
        if (orientation_degrees((u16)raw) != expected)
            CHECK_CASE(false, str_fmt(&g_arena, "0x%04X", raw));
    }
}

#ifndef _WIN32

// Everything these tests write is in this folder.
static const char *g_home;
static char *in_home(const char *name) {
    return path_join(&g_arena, g_home, name);
}

// ---- displays and themes

// A stand-in for a desktop tool: prints `text`, or fails when it is NULL. What it was asked is
// added to "log".
static void fake_tool(const char *name, const char *text) {
    char *path = path_join(&g_arena, in_home("bin"), name);
    write_text(path,
               str_fmt(&g_arena, "#!/bin/sh\necho \"%s $*\" >> '%s'\n%s\ncat <<'END'\n%s\nEND\n",
                       name, in_home("log"), text ? "" : "exit 1", text ? text : ""),
               NULL);
    chmod(path, 0755);
}
static void check_log(const char *want) {
    CHECK_TEXT(read_text(&g_arena, in_home("log")), want);
    remove_file(in_home("log"));
}
static const char *display_text(const OsDisplay *d) {
    return str_fmt(&g_arena, "%s %ux%u+%d+%d %u Hz %u%s", d->id, d->width, d->height, d->bounds.x,
                   d->bounds.y, d->refresh_hz, d->orientation, d->primary ? " primary" : "");
}

static void test_displays(void) {
    size_t count;
    fake_tool(
        "hyprctl",
        "[{\"name\":\"DP-1\",\"width\":2560,\"height\":1440,\"refreshRate\":143.97,\"x\":-10,\"y\":0,\"transform\":3,\"focused\":true},"
        "{\"name\":\"no size\"}, 5, {\"name\":\"DP-2\",\"width\":1920,\"height\":1080,\"transform\":9}]");
    OsDisplay *d = os_displays(&g_arena, &count);
    CHECK(count == 2);
    if (count == 2) {
        CHECK_TEXT(display_text(&d[0]), "DP-1 2560x1440+-10+0 144 Hz 270 primary");
        CHECK_TEXT(display_text(&d[1]), "DP-2 1920x1080+0+0 60 Hz 0");
    }
    fake_tool("hyprctl", NULL);
    fake_tool(
        "xrandr",
        "Screen 0: minimum 320 x 200, current 4480 x 1440, maximum 16384 x 16384\n"
        "DP-1 connected primary 2560x1440+1920+0 (normal left inverted right x axis y axis) 597mm x 336mm\n   2560x1440     59.95*+ 143.97\n"
        "HDMI-1 disconnected (normal left inverted right x axis y axis)\nDP-2 connected (normal left)\nDP-3 connected 1080x1920+-1080+-20 left");
    d = os_displays(&g_arena, &count);
    CHECK(count == 3);
    if (count == 3) {
        CHECK_TEXT(display_text(&d[0]), "DP-1 2560x1440+1920+0 60 Hz 0 primary");
        CHECK_TEXT(display_text(&d[1]), "DP-2 1920x1080+0+0 60 Hz 0");
        CHECK_TEXT(display_text(&d[2]), "DP-3 1080x1920+-1080+-20 60 Hz 0");
    }
    check_log("hyprctl monitors -j\nhyprctl monitors -j\nxrandr --query\n");
}

static void test_desktop_tools(void) {
    static const char *const tools[] = {
        "hyprctl", "xrandr", "kscreen-doctor", "gsettings", "plasma-apply-colorscheme", "colormgr"};
    Err err = {0};
    for (size_t i = 0; i < COUNT(tools); i++)
        fake_tool(tools[i], NULL);
    CHECK(!os_rotate("x", "DP-1", 90, &err));
    CHECK_TEXT(err.msg, "couldn't rotate DP-1 (tried xrandr, kscreen-doctor, hyprctl)");
    check_log(
        "xrandr --output DP-1 --rotate right\nkscreen-doctor output.DP-1.rotation.right\nhyprctl keyword monitor DP-1,preferred,auto,1,transform,1\n");
    CHECK(!os_rotate("x", NULL, 90, &err)
          && str_eq(err.msg, "missing connector name for Linux rotation"));
    CHECK(!os_rotate("x", "DP-1", 45, &err) && str_eq(err.msg, "unsupported orientation: 45"));
    CHECK(!os_set_hdr("DP-1", true, &err));
    CHECK(!os_set_app_theme(false, &err));
    check_log(
        "kscreen-doctor output.DP-1.hdr.enable\ngsettings set org.gnome.desktop.interface color-scheme prefer-dark\n"
        "plasma-apply-colorscheme org.kde.breezedark.desktop\n");
    CHECK(os_themes().app_light);
    fake_tool("gsettings", "'prefer-dark'");
    CHECK(!os_themes().app_light && !os_themes().system_light);
}

// ---- colour profiles

static void test_icc(void) {
    static const char *const names[] = {"b.icc", "A.ICM", ".icc", "notes.txt", "c.icc.bak"};
    Err err = {0};
    make_dirs(in_home("source"), NULL);
    set_variable("HOME", in_home("me"));
    for (size_t i = 0; i < COUNT(names); i++) {
        char *source = path_join(&g_arena, in_home("source"), names[i]);
        write_text(source, names[i], NULL);
        char *dest = icc_install(&g_arena, source, &err);
        CHECK(dest != NULL);
        if (dest) CHECK_TEXT(read_text(&g_arena, dest), names[i]);
    }
    make_dirs(in_home("me/.local/share/icc/folder.icc"), NULL);
    size_t mine = 0;
    StrList list = icc_list(&g_arena);
    for (size_t i = 0; i < list.len; i++)
        if (str_starts(list.at[i], in_home("me/"))) mine++;
    CHECK_CASE(mine == 2, list_join(&g_arena, &list, ", "));
    CHECK(!icc_install(&g_arena, in_home("source"), &err)
          && !icc_install(&g_arena, "/dev/null", &err));
    CHECK_TEXT(err.msg, "ICC profile not found: /dev/null");
}

#endif

int main(void) {
    test_orientation();
#ifndef _WIN32
    g_home = use_private_home(&g_arena);
    make_dirs(in_home("bin"), NULL);
    set_variable("PATH", str_fmt(&g_arena, "%s:/usr/bin:/bin", in_home("bin")));
    test_displays();
    test_desktop_tools();
    test_icc();
    remove_folder(&g_arena, g_home);
#endif
    arena_release(&g_arena);
    return failures != 0;
}
