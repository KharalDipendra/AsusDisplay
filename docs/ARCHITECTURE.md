# How the source is laid out

For anyone about to change the code. It takes a C11 compiler and `make`; there is nothing to configure or fetch.

```sh
make                 # both programs, in build/linux
make OS=windows      # the same for Windows, with mingw-w64, in build/windows
make check           # the tests
make check DEBUG=1   # the tests again, watched by the address and undefined-behaviour checkers
```

## No toolkit

The app draws its own window. There is no GTK, Qt or web view below it, and no layer that hides the operating system.
On Linux it writes the Wayland, X11 and D-Bus protocols to their sockets itself; on Windows it calls Win32. Every pixel, letters
included, is drawn by our own renderer into memory that the display server reads. The programs link nothing but the C library and, on
Windows, the system's own DLLs.

That is a deliberate choice: the code should say directly what the machine does. The path from a slider to the bytes on the
monitor's wire is a handful of plain function calls that you can read from top to bottom. So please don't add a library, a toolkit or
an interface "in case we need another backend". The price is that we write more ourselves, and that anything a desktop
expects of an app, such as clipboard, tray icon and file dialogs, is our job too.

## Folders

Each folder uses only the ones above it, except that `src/platform/report.c` reads monitors to describe them. `src/cli` and `src/gui` do not use each other.

| Folder | What is in it |
|---|---|
| `src/base` | integer types, arenas, text, errors, files, processes, threads, JSON, SHA-256. Read `src/base/base.h` first |
| `src/platform` | the settings folder, the connection between tool and app, ICC profiles, display settings of the system |
| `src/protocol` | touches no hardware: DDC/CI packets, EDID, capabilities strings, and the table of all settings in `src/protocol/catalog.c` |
| `src/transport` | the wires: `/dev/i2c-N` or dxva2 for monitors, USB HID, HTTP |
| `src/device` | a monitor with its quirks, the light bar, the dial, ZenScreen batteries, firmware checks, factory reports |
| `src/automation` | profiles, schedule, rules per program, keyboard shortcuts |
| `src/update` | finds a newer release, checks its SHA-256 and installs it |
| `src/cli` | the command-line tool `asusdisplay` |
| `src/gui` | the app `asusdisplay-gui` |

A file `name_linux.c` or `name_windows.c` holds what differs between the systems, and `name.c` what doesn't. The header says what
both must do. The version is written once, in `src/version.h`.

`src/gui` is the largest folder. From the outside in:

| Files | What they do |
|---|---|
| `window.h`, `desktop_*`, `x11_*`, `wayland_*`, `*_windows.c` | the window, input, clipboard, tray, dialogs and global shortcuts |
| `font`, `text`, `path`, `draw`, `icons`, `theme` | the renderer: font files, lines of text, shapes, and painting only what changed |
| `ui*` | widgets. A page is a function that runs from the top for every frame and describes what to show; see `ui.h` |
| `app*`, `navigation`, `settings`, `i18n` | what the app knows and what a person can do in it. No pixels |
| `worker*`, `messages`, `daemon` | the thread that owns the monitors, its two queues, and the local server for the command-line tool |

## Threads

| Thread | Owns | Talks to the others through |
|---|---|---|
| main | the window, everything on screen, the one `App` | commands to the worker, events from it |
| worker | every monitor and USB device; all automation runs here | the two queues in `messages.c` |
| local server | one loopback connection at a time from the command-line tool | hands the request to the worker and waits for the answer |
| gamepad | the controller, while that feature is on | events, like the worker |
| window (Windows only) | the native window, which Windows blocks while it is dragged | the event queue in `desktop_windows.c` |

Updates, a file dialog on Windows, and one shown by another program on Linux, get a short-lived thread each.
Messages are structs that are copied into a queue and carry their own memory, so no two threads work on the same data. The main
thread never waits for a monitor: it shows the expected result at once, and the worker's answer corrects it.

The command-line tool has no threads of its own except for firmware checks. When the app is running, the tool asks it to do the
work, because two programs must not talk to one monitor at the same time.

## Rules

- **Direct code.** Functions do one job and call the system themselves. Repeated cases become a table, not a chain of functions.
  No callback tables, no wrappers that only pass things on.
- **Memory** of unknown size comes from an `Arena` that the caller passes in and that is released as a whole. There is no `free` per object.
- **Errors.** What can fail returns `bool` or a pointer and writes the reason to an `Err`: `return fail(err, "cannot open %s", path);`.
  People get to read that text as it is.
- **Text** is UTF-8 and NUL-terminated, paths too. It becomes UTF-16 only at the Win32 call.
- **Nothing from outside is trusted.** Monitor replies, font files, display server and bus messages and downloads are checked for length
  before they are read.
- **Never remove a pause or a retry** in the transport or device code without a monitor to prove it is not needed. They are there
  because hardware needs them.
- **No polling** where the system can wake us, and nothing slow on the main thread.
- **Files stay compatible.** Settings, profiles, JSON output, exit codes and the names of release files are what version 1.2 wrote and
  what installed copies and people's scripts look for.
- **Comments say why.** Four spaces, lines up to about 130 characters, no compiler warnings on either system.

## Tests

Every C file in `tests` is a program that returns 0 when all is well. It links against the archives, so it can define its own `ddc_get`
or `hid_read` and that one is used instead. `tests/repo_hygiene.py` checks versions, links and packaging. To run the real programs
without a monitor, use the simulated ones in [tests/fake](../tests/fake/README.md); `tests/compare_cli.py` runs hundreds of command lines
through two builds of the tool and reports every difference.

## Adding a setting

Add a row to the right table in `src/protocol/catalog.c`. The command-line tool, profiles, reports and the app's pages all read
that table. Try it with `asusdisplay features` and `asusdisplay get NAME`, and add the monitor's values to a file in
`tests/fake/monitors`.

## Making a release

1. Write the new version in `src/version.h`, both lines.
2. `python3 packaging/set_download_links.py vX.Y.Z` puts it into the README and the Arch package. `make check` complains if they differ.
3. Push the tag `vX.Y.Z`. `.github/workflows/release.yml` builds, packages and publishes.
