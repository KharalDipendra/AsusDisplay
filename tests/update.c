// Updates: which version is newer, which file fits this installation, and that nothing unverified
// is ever installed.
#include "online/update.h"
#include "online/version_compare.h"
#include "base/console.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/json.h"
#include "base/process.h"
#include "base/sha256.h"
#include "base/text.h"
#include <stdio.h>
#include <stdlib.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

static int g_failed;
static Arena g_arena;

static void check(bool ok, const char *what, const char *detail) {
    if (ok) return;
    err_fmt("FAILED: %s: %s\n", what, detail);
    g_failed++;
}
static void check_text(const char *got, const char *want, const char *what) {
    check(str_eq(got, want), what,
          str_fmt(&g_arena, "got \"%s\", expected \"%s\"", got ? got : "(null)",
                  want ? want : "(null)"));
}

// ---- versions

static void test_versions(void) {
    // Oldest first. Versions on one line are the same version.
    static const char *const order[][3] = {
        {"0.0.1"},
        {"0.1.0-alpha"},
        {"0.1.0-alpha.1"},
        {"0.1.0-alpha.beta"},
        {"0.1.0-beta"},
        {"0.1.0-beta.2"},
        {"0.1.0-beta.11"},
        {"0.1.0-rc.1"},
        {"0.1.0", "v0.1", "0.1.0+build.1"},
        {"0.1.1"},
        {"0.2.0"},
        {"0.3.4-rc.1"},
        {"0.3.4", " V0.3.4+git.abc "},
        {"0.10.0"},
        {"1.0.0-0"},
        {"1.0.0-1", "1.0.0-01"},
        {"1.0.0-10"},
        {"1.0.0-a"},
        {"1.0.0-a.1"},
        {"1.0.0-a.b"},
        {"1.0.0-b"},
        {"1.0.0", "1"},
        {"1.0.1"},
        {"1.2.2"},
        {"1.10.0"},
        {"18446744073709551615.0.0"},
    };
    for (size_t i = 0; i < COUNT(order); i++)
        for (size_t j = 0; j < COUNT(order); j++)
            for (size_t a = 0; a < 3 && order[i][a]; a++)
                for (size_t b = 0; b < 3 && order[j][b]; b++) {
                    const char *current = order[i][a], *latest = order[j][b];
                    char *pair = str_fmt(&g_arena, "%s and %s", current, latest);
                    check(version_is_newer(current, latest) == (i < j), "newer version", pair);
                    check(version_compare(current, latest) == (i > j) - (i < j), "version order",
                          pair);
                }
    static const char *const invalid[] = {
        "",       "v",     "vv1.0", "1.", "1..0",  ".1",       "1.2.3.4",
        "1.0.0-", "a.b.c", "-1",    "+1", "0x1.0", "1.0.0 -a", "18446744073709551616.0.0"};
    for (size_t i = 0; i < COUNT(invalid); i++) {
        check(!version_is_newer("0.0.1", invalid[i]), "invalid latest version", invalid[i]);
        check(!version_is_newer(invalid[i], "9.9.9"), "invalid current version", invalid[i]);
    }
}

// ---- release description

static const char RELEASE[] =
    "{\"tag_name\":\" v1.3.0 \",\"html_url\":\"https://github.com/a/b/releases/v1.3.0\",\"body\":\"What's new\",\"assets\":["
    "{\"name\":\"old-x86_64.AppImage\",\"browser_download_url\":\"https://github.com/old\"},"
    "{\"name\":\"AsusDisplay-1.3.0-Setup-x86_64.exe\",\"browser_download_url\":\"https://github.com/setup\",\"size\":1},"
    "{\"name\":\"asusdisplay-v1.3.0-windows-x86_64.zip\",\"browser_download_url\":\"https://github.com/zip\",\"size\":2},"
    "{\"name\":\"AsusDisplay-1.3.0-x86_64.AppImage\",\"browser_download_url\":\"https://github.com/appimage\",\"size\":3},"
    "{\"name\":\"asusdisplay_1.2.9_amd64.deb\",\"browser_download_url\":\"https://github.com/deb\",\"size\":4},"
    "{\"name\":\"sha256sums.TXT\",\"browser_download_url\":\"https://github.com/sums\",\"size\":5}]}";

static void test_release(void) {
    static const struct {
        InstallKind kind;
        const char *id, *asset;
    } expected[] = {
        {INSTALL_WINDOWS_SETUP, "windows-installer", "AsusDisplay-1.3.0-Setup-x86_64.exe"},
        {INSTALL_WINDOWS_PORTABLE, "windows-portable", "asusdisplay-v1.3.0-windows-x86_64.zip"},
        {INSTALL_APPIMAGE, "linux-app-image", "AsusDisplay-1.3.0-x86_64.AppImage"},
        {INSTALL_DEB, "linux-deb",
         "asusdisplay_1.2.9_amd64.deb"}, // the exact name is missing, the ending fits
        {INSTALL_TARBALL, "linux-tarball", NULL},
        {INSTALL_PACKAGE_MANAGER, "external-package-manager", NULL},
    };
    UpdateInfo u;
    Err err = {0};
    for (size_t i = 0; i < COUNT(expected); i++) {
        check(update_parse(&g_arena, RELEASE, "1.2.2", expected[i].kind, &u, &err), "release",
              err.msg);
        check_text(u.asset_name, expected[i].asset, expected[i].id);
        check_text(install_id(u.kind), expected[i].id, "kind");
        check(u.available, "update available", expected[i].id);
        check_text(u.sums_url, "https://github.com/sums", "checksum file");
    }
    check_text(
        json_text(&g_arena, update_json(&g_arena, &u), false),
        "{\"current_version\":\"1.2.2\",\"latest_version\":\"1.3.0\",\"tag\":\"v1.3.0\",\"release_url\":\"https://github.com/a/b/releases/v1.3.0\","
        "\"notes\":\"What's new\",\"update_available\":true,\"install_kind\":\"external-package-manager\",\"asset_name\":null,\"asset_url\":null,"
        "\"asset_size\":null,\"sha256sums_url\":\"https://github.com/sums\"}",
        "JSON");

    check(update_parse(&g_arena, "{\"tag_name\":\"v1.2.2\",\"body\":null}", "1.2.2", INSTALL_DEB,
                       &u, &err),
          "smallest release", err.msg);
    check(!u.available && !u.asset_name && !u.sums_url, "smallest release", "unexpected files");
    check_text(u.release_url, "https://github.com/KharalDipendra/AsusDisplay/releases/latest",
               "default page");
}

static void test_broken_releases(void) {
    static const char *const broken[] = {
        "",
        "{",
        "null",
        "[]",
        "{}",
        "{\"tag_name\":1}",
        "{\"tag_name\":\"  \"}",
        "{\"message\":\"rate limit exceeded\"}",
        "{\"tag_name\":\"v1\",\"html_url\":null}",
        "{\"tag_name\":\"v1\",\"body\":1}",
        "{\"tag_name\":\"v1\",\"assets\":{}}",
        "{\"tag_name\":\"v1\",\"assets\":[null]}",
        "{\"tag_name\":\"v1\",\"assets\":[{\"name\":\"a\"}]}",
        "{\"tag_name\":\"v1\",\"assets\":[{\"name\":\"a\",\"browser_download_url\":\"b\",\"size\":-1}]}"};
    UpdateInfo u;
    for (size_t i = 0; i < COUNT(broken); i++)
        check(!update_parse(&g_arena, broken[i], "1", INSTALL_DEB, &u, NULL),
              "broken release accepted", broken[i]);
    Arena t = {0};
    for (size_t n = 0; n < sizeof RELEASE - 1; n++) {
        check(!update_parse(&t, str_dupn(&t, RELEASE, n), "1", INSTALL_DEB, &u, NULL),
              "cut off release accepted", "");
        arena_reset(&t);
    }
    arena_release(&t);
}

// ---- safety

static void test_addresses(void) {
    static const char *const good[] = {
        "https://github.com/KharalDipendra/AsusDisplay/releases/download/v0.3.4/a.zip",
        "https://GitHub.com:443/a", "https://objects.githubusercontent.com/asset",
        "https://release-assets.githubusercontent.com/asset"};
    static const char *const bad[] = {"http://github.com/a.zip",
                                      "https://github.com:8443/a.zip",
                                      "https://evil-github.com/a.zip",
                                      "https://github.com.evil.com/a.zip",
                                      "https://github.com@evil.com/a.zip",
                                      "https://github.com./a",
                                      "https://evil.com#github.com",
                                      "",
                                      "https:///x"};
    for (size_t i = 0; i < COUNT(good); i++)
        check(release_url_allowed(good[i]), "address refused", good[i]);
    for (size_t i = 0; i < COUNT(bad); i++)
        check(!release_url_allowed(bad[i]), "address allowed", bad[i]);
}

#define HASH_A "abababababababababababababababababababababababababababababababab"
#define HASH_B "CDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCDCD"
#define HASH_B_LOWER "cdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcd"
static void test_sums(void) {
    static const struct {
        const char *sums, *hash;
    } cases[] = {
        {HASH_A "  a.zip\n", HASH_A},
        {HASH_A " *a.zip", HASH_A},
        {HASH_A "  ./a.zip\r\n" HASH_B "  a.zip", HASH_A},
        {HASH_B "\ta.zip", HASH_B_LOWER},
        {"# " HASH_A "  a.zip\n\n  " HASH_B "   **./a.zip  \n", HASH_B_LOWER},
        {"", NULL},
        {HASH_A, NULL},
        {HASH_A "a.zip", NULL},
        {HASH_A "0  a.zip", NULL},
        {HASH_A "  a.zip.sig\n" HASH_A "  dir/a.zip", NULL},
        {"abab  a.zip", NULL},
    };
    for (size_t i = 0; i < COUNT(cases); i++)
        check_text(sums_find(&g_arena, cases[i].sums, "a.zip"), cases[i].hash, "checksum");
}

static UpdateInfo sample(InstallKind kind, const char *name) {
    return (UpdateInfo){.current = "1.2.2",
                        .latest = "1.3.0",
                        .tag = "v1.3.0",
                        .release_url = "https://github.com/page",
                        .notes = "",
                        .asset_name = name,
                        .asset_url = "https://github.com/download/asset",
                        .sums_url = "https://github.com/download/sums",
                        .kind = kind,
                        .available = true};
}
static void check_manual(UpdateInfo u, const char *what) {
    UpdateOutcome out = {.restarting = true};
    Err err = {0};
    check(update_apply(&g_arena, &u, false, true, &out, &err) && !out.restarting && out.message,
          what, "should be left to the user");
    check_text(out.url, "https://github.com/page", what);
}
static void check_refused(UpdateInfo u, const char *message) {
    UpdateOutcome out;
    Err err = {0};
    check(!update_apply(&g_arena, &u, false, true, &out, &err), "update refused", message);
    check(str_starts(err.msg, message), "reason",
          str_fmt(&g_arena, "got \"%s\", expected \"%s\"", err.msg, message));
}

static void test_refusals(void) {
    UpdateInfo u = sample(INSTALL_PACKAGE_MANAGER, "a.zip");
    check_manual(u, "package manager");
    check_manual(sample(INSTALL_WINDOWS_PORTABLE, NULL), "no file for this system");
    u = sample(INSTALL_WINDOWS_PORTABLE, "a.zip");
    u.sums_url = NULL;
    check_manual(u, "no checksums");
    u.sums_url = "https://evil.example/SHA256SUMS.txt";
    check_refused(u, "release download URL must use HTTPS on an official GitHub host");
    u = sample(INSTALL_WINDOWS_PORTABLE, "a.zip");
    u.asset_url = "http://github.com/a.zip";
    check_refused(u, "release download URL must use HTTPS on an official GitHub host");
    static const char *const names[] = {"",   ".",           "..",       "../a.zip", "a/b.zip",
                                        "a/", "/etc/passwd", "a\\b.zip", "C:a.zip"};
    for (size_t i = 0; i < COUNT(names); i++)
        check_refused(sample(INSTALL_WINDOWS_PORTABLE, names[i]),
                      "unsafe release asset filename: ");
}

// ---- whole updates, with stand-ins for curl and the package tools

#ifndef _WIN32

static char *g_box; // everything these tests touch is in here

static char *in_box(const char *name) {
    return path_join(&g_arena, g_box, name);
}
static void put(const char *name, const char *text, mode_t mode) {
    Err err = {0};
    check(write_text(in_box(name), text, &err) && chmod(in_box(name), mode) == 0, name, err.msg);
}
static void run(const char *const *argv) {
    check(proc_run(&g_arena, argv, 20000).code == 0, "program", argv[0]);
}

static void put_sums(const char *asset, const char *served) {
    Bytes data = {0};
    Sha256 h;
    char hash[65];
    check(read_bytes(&g_arena, in_box(served), &data, NULL), "read", served);
    sha256_init(&h);
    sha256_add(&h, data.ptr, data.len);
    sha256_hex(&h, hash);
    put("web/sums", str_fmt(&g_arena, "%s  %s\n", hash, asset), 0644);
}

static void set_up(void) {
    char *template = path_join(&g_arena, temp_dir(&g_arena), "asusdisplay-test-XXXXXX");
    g_box = mkdtemp(template);
    if (!g_box) {
        check(false, "temporary folder", template);
        return;
    }
    static const char *const folders[] = {"bin", "web", "run", "tree/asusdisplay-1.3.0", "bad"};
    for (size_t i = 0; i < COUNT(folders); i++)
        check(make_dirs(in_box(folders[i]), NULL), "folder", folders[i]);
    setenv("BOX", g_box, 1);
    setenv("XDG_RUNTIME_DIR", in_box("run"), 1);
    setenv("PATH", str_fmt(&g_arena, "%s/bin:/usr/bin:/bin", g_box), 1);
    // Serves files from "web" by the last part of the address, and says 200 where the caller asked
    // for the status.
    put("bin/curl",
        "#!/bin/sh\n[ -f \"$BOX/web/none\" ] && exit 7\nfor last; do :; done\ncat \"$BOX/web/${last##*/}\" || exit 22\n"
        "case \" $* \" in *' -w '*) printf 200;; esac\n",
        0755);
    put("bin/pkexec", "#!/bin/sh\nexec \"$@\"\n", 0755);
    put("bin/apt-get",
        "#!/bin/sh\necho \"$*\" > \"$BOX/apt.log\"\n[ -f \"$BOX/apt.fail\" ] || exit 0\necho 'E: no space' >&2\nexit 100\n",
        0755);
}

static bool apply(InstallKind kind, const char *name, UpdateOutcome *out, Err *err) {
    UpdateInfo u = sample(kind, name);
    *out = (UpdateOutcome){0};
    *err = (Err){0};
    return update_apply(&g_arena, &u, false, false, out, err);
}
static size_t staged(void) {
    return list_dir(&g_arena, in_box("run/asusdisplay")).len;
}

static void test_appimage(void) {
    UpdateOutcome out;
    Err err;
    char *target = in_box("My App's.AppImage");
    put("My App's.AppImage", "old", 0755);
    put("web/asset", "new program", 0644);
    setenv("APPIMAGE", target, 1);

    put("web/sums", HASH_A "  a.AppImage\n", 0644);
    check(!apply(INSTALL_APPIMAGE, "a.AppImage", &out, &err), "wrong checksum", "accepted");
    check(str_starts(err.msg,
                     "SHA-256 verification failed for a.AppImage: expected " HASH_A ", got "),
          "wrong checksum", err.msg);
    put("web/sums", HASH_A "  other\n", 0644);
    check(!apply(INSTALL_APPIMAGE, "a.AppImage", &out, &err), "missing checksum", "accepted");
    check_text(err.msg, "checksum for a.AppImage not found in SHA256SUMS.txt", "missing checksum");
    check_text(read_text(&g_arena, target), "old", "untouched program");

    put_sums("a.AppImage", "web/asset");
    check(apply(INSTALL_APPIMAGE, "a.AppImage", &out, &err) && out.restarting, "AppImage", err.msg);
    check_text(out.message, "Updated AppImage to AsusDisplay v1.3.0.", "AppImage");
    check_text(read_text(&g_arena, target), "new program", "new program");
    struct stat st;
    check(stat(target, &st) == 0 && (st.st_mode & 0777) == 0755, "mode of the new program", target);
    check(stat(in_box("run/asusdisplay"), &st) == 0 && (st.st_mode & 0777) == 0700,
          "private staging folder", g_box);
    check(staged() == 0, "staging folder", "not cleaned up");

    put("web/none", "", 0644);
    check(!apply(INSTALL_APPIMAGE, "a.AppImage", &out, &err)
              && str_starts(err.msg, "failed to fetch SHA256SUMS.txt: "),
          "no network", err.msg);
    remove_file(in_box("web/none"));
    unsetenv("APPIMAGE");
}

static void test_deb(void) {
    UpdateOutcome out;
    Err err;
    put_sums("a.deb", "web/asset");
    check(apply(INSTALL_DEB, "a.deb", &out, &err) && out.restarting, "package",
          out.message ? out.message : err.msg);
    check_text(out.message, "Installed AsusDisplay v1.3.0 (.deb).", "package");
    const char *log = read_text(&g_arena, in_box("apt.log"));
    check(log && str_starts(log, "install -y /") && str_ends(log, "/a.deb\n"), "apt-get",
          log ? log : "not run");
    check(staged() == 0, "staging folder", "not cleaned up");

    put("apt.fail", "", 0644);
    check(apply(INSTALL_DEB, "a.deb", &out, &err) && !out.restarting, "failed package",
          "reported as done");
    check(
        str_starts(
            out.message,
            "Automatic .deb installation failed (E: no space). Run manually:\n  sudo apt install /"),
        "failed package", out.message);
    check(staged() == 1, "package for the user", "gone");
}

static void test_tarball(void) {
    UpdateOutcome out;
    Err err;
    put("tree/asusdisplay-1.3.0/install.sh", "echo installed > \"$BOX/installed\"\n", 0644);
    run((const char *[]){"tar", "-czf", in_box("web/asset"), "-C", in_box("tree"),
                         "asusdisplay-1.3.0", NULL});
    put_sums("a.tar.gz", "web/asset");
    check(apply(INSTALL_TARBALL, "a.tar.gz", &out, &err) && out.restarting, "tarball",
          out.message ? out.message : err.msg);
    check_text(out.message, "Installed AsusDisplay v1.3.0 from tarball.", "tarball");
    check_text(read_text(&g_arena, in_box("installed")), "installed\n", "install script");

    // A script that is a link could point at anything.
    check(symlink(in_box("tree/asusdisplay-1.3.0/install.sh"), in_box("bad/install.sh")) == 0,
          "link", g_box);
    run((const char *[]){"tar", "-czf", in_box("web/asset"), "-C", in_box("bad"), "install.sh",
                         NULL});
    put_sums("a.tar.gz", "web/asset");
    check(!apply(INSTALL_TARBALL, "a.tar.gz", &out, &err), "linked install script", "accepted");
    check_text(err.msg, "extracted tarball does not contain a regular install.sh",
               "linked install script");

    put("web/asset", "not an archive", 0644);
    put_sums("a.tar.gz", "web/asset");
    check(!apply(INSTALL_TARBALL, "a.tar.gz", &out, &err)
              && str_starts(err.msg, "tar failed to extract "),
          "broken tarball", err.msg);
}

static void test_whole_updates(void) {
    set_up();
    if (!g_box) return;
    test_appimage();
    test_deb();
    test_tarball();
    run((const char *[]){"/bin/rm", "-r", "--", g_box, NULL});
}

#endif

int main(void) {
    test_versions();
    test_release();
    test_broken_releases();
    test_addresses();
    test_sums();
    test_refusals();
#ifndef _WIN32
    test_whole_updates();
#endif
    arena_release(&g_arena);
    return g_failed != 0;
}
