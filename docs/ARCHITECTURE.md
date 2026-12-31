# Architecture

How AsusDisplay is put together, and why. Read this before you change more than one file. If the code and this page disagree, one of
them has a bug: fix it in the same commit.

- [What the program has to be good at](#what-the-program-has-to-be-good-at)
- [The parts](#the-parts)
- [Four ideas that shape everything](#four-ideas-that-shape-everything)
- [Who owns what](#who-owns-what)
- [The journey of one change](#the-journey-of-one-change)
- [Where the hardware rules live](#where-the-hardware-rules-live)
- [Errors, memory and state](#errors-memory-and-state)
- [Hard cases](#hard-cases)
- [Decisions](#decisions)
- [What the build checks](#what-the-build-checks)
- [How to](#how-to)

## What the program has to be good at

These facts about the job decide the design. Everything below follows from them.

1. **Monitors are slow and answer one question at a time.** One DDC/CI read takes about 45 ms, most of it a pause the monitor needs. Reading
   all settings takes seconds. So nothing that draws may ever wait for a monitor, and every read that can be avoided should be.
2. **Monitors change things on their own.** Picking a picture mode replaces dozens of values. The blue light filter moves brightness. ELMB
   switches VRR off. Knowing *what a write changes* is the hardest knowledge in this program, and it must exist once.
3. **Monitors lie and disappear.** They answer with the old mode while they switch, report settings they lock, and stop answering when the
   cable, the input or the sleep state changes.
4. **There are two ways in.** The command-line tool and the app must do the same thing to the same monitor and say the same about it, also when both
   run at once.
5. **It must be small and direct.** From a click to the bytes on the wire there are plain function calls and one queue. No toolkit, no
   library, no layer of interfaces.

## The parts

Every folder in `src` is a part with one job. A part may include headers only from the parts named beside it. `make check` fails when an
`#include` breaks this table, which lives in [`src/PARTS`](../src/PARTS).

| Part | Its one job | May use |
|---|---|---|
| `base` | Memory, text, files, processes, threads, JSON, and on Windows the list of attached displays, which `bus` and `system` both need. Knows nothing about monitors | nothing |
| `bus` | Bytes on wires: DDC/CI over I2C or dxva2, USB HID, HTTP. Knows no product | `base` |
| `monitor` | What a monitor is, what its settings mean and how the hardware behaves. **The core** | `base` `bus` |
| `gadgets` | The other ASUS hardware on the desk: light bar and ProArt dial | `base` `bus` |
| `system` | The computer: displays, HDR, theme, colour profiles, programs in use, idle time, starting at sign-in | `base` |
| `online` | What comes from the internet: firmware versions, factory colour reports, new releases of this program | `base` `bus` |
| `saved` | What the user has saved: preferences, profiles, schedule, program rules, shortcuts, light bar rules. Files, and what they say should be in effect now | `base` `monitor` `gadgets` `system` |
| `remote` | What the command-line tool can ask of a set of monitors, the answers, and the connection that carries both to a running app | `base` `monitor` `saved` `system` |
| `cli` | The program `asusdisplay` | all of the above but `gadgets` |
| `service` | The thread that owns all hardware while the app runs | all of the above but `cli` |
| `draw` | Pixels in memory: font files, lines of text, shapes, colours | `base` |
| `desktop` | The window, keyboard, mouse, clipboard, tray, dialogs: X11, Wayland, D-Bus and Win32, spoken directly | `base` `draw` |
| `ui` | Widgets | `base` `draw` `desktop` |
| `app` | The program `asusdisplay-gui`: what is on screen and what a person can do | all of the above but `cli` |

```
            cli ───────────────┐                 app ──── ui ──── desktop ──── draw
             │                 │                  │
             │              remote ◄── service ◄──┘        (service and app talk through two queues)
             │                 │          │
             └────────┬────────┘          ├── gadgets
                      │                   ├── online
                    saved ◄───────────────┤
                      │                   └── system
                   monitor
                      │
                     bus
                      │
                    base                  (used by everything)
```

`monitor` is the middle of the program. It is complete without the app, the service or a window: the command-line tool is `monitor` with a
thin shell around it.

A file `name_linux.c` or `name_windows.c` holds what differs between the two systems and `name.c` what does not. Their header says what
both have to do. The Makefile picks one of them, so there is nothing to choose while the program runs.

## Four ideas that shape everything

**1. A setting has a number, not a name.** `SettingId` in [`monitor/setting.h`](../src/monitor/setting.h) lists every setting that exists:
`SETTING_BRIGHTNESS`, `SETTING_VRR` and about a hundred more. Inside the program settings are found, compared and switched on by this number.
The names (`brightness`, `vrr`) are only for people and files. They are read in one place, `setting_by_key()`, and only where text comes
in: the command line, the connection to the tool, a saved file.

**2. A value is one 16-bit number, whatever the kind of setting.** For a slider it is what the scale shows, for a switch 0 or 1, for a list the
value of the choice. Text such as `+5`, `on` or `racing` is turned into an `Edit` by `edit_parse()` where it comes in. From there on nobody
parses anything. "Was this changed?" is `value != baseline`.

**3. What a write changes is data.** [`monitor/rules.c`](../src/monitor/rules.c) has a table that says, for each code that has side effects,
which other values change, how long the monitor needs, and how to tell that it is done. The same table decides which remembered values are
thrown away and which rows on screen are read again, so the two can't disagree.

**4. One owner, and copies for everyone else.** Hardware belongs to one thread. What the app shows is a copy, sent as a message. No lock
protects any monitor, because no two threads ever see the same one.

## Who owns what

### Threads

| Thread | Owns | Talks through |
|---|---|---|
| main | the window, `App` and everything on screen | takes `Event`s, sends `Request`s |
| service | every open monitor and USB device, the baselines, the timers of everything automatic | takes `Request`s, sends `Event`s |
| server | the local socket on which `asusdisplay` and a second start of the app call | sends a `Request` and waits for its answer |
| gamepad | the open gamepad devices | sends `Event`s |
| download | one firmware file, update or report at a time; ends when it is done | sends `Event`s |

On Windows the window has a thread of its own as well, because moving a window blocks the thread it belongs to.

A `Request` and an `Event` are tagged unions: `kind` says which member counts, and each kind has a member with its own named fields. Whatever a
message points to lives in the message's own arena, which moves with it. There are two queues, both in
[`service/channel.h`](../src/service/channel.h), and they are the only memory that threads share.

### Inside `monitor`

| File | Owns |
|---|---|
| `model` | what the name of a model tells: product line, OLED, dock |
| `setting`, `catalog` | the table of all settings. It is constant: `const Setting *` can be kept and passed between threads |
| `edit` | text to `Edit`, value to text |
| `registers` | the codes of one monitor: reading, writing, and remembering what is still true |
| `rules` | how the hardware behaves (see below) |
| `monitor` | one open monitor: who it is, which settings it has, reading and changing one setting |
| `snapshot` | the values of many codes at once: taking them, putting them back in an order the monitor can follow |
| `finder` | finding monitors, and picking one by what the user typed |

### Inside `service`

The service thread runs a loop: do the next request; if there is none, do what a timer says is due; if nothing is due, read a monitor that has
not been read yet; otherwise sleep until the next of these. Its state is split between parts that do not know each other:

| File | Owns |
|---|---|
| `service` | the loop and the timers. Decides *when*, never *how* |
| `desk` | the monitors: the list, looking for them again, and what is remembered about one that went away |
| `change` | carrying out an `Edit`: write, wait as the rules say, read back what changed, copy it to monitors of the same model |
| `baseline` | what "Revert" goes back to: taking it, comparing with it, restoring it |
| `autopilot` | the schedule, program rules, dimming when idle, rotation: what should be in effect, and what already is |
| `gadget_care` | light bar and dial |
| `computer` | the settings of the operating system that the app shows |
| `downloads` | the threads that fetch things |
| `calls` | answering the command-line tool, with the monitors that are open already |

### Inside `app`

`App` is a list of small structs, one per subject, each with its own header and file: `MonitorsView`, `AutomationView`, `GadgetsView`,
`ComputerView`, `UpdateView`, `Dialogs`. Each has the same three kinds of function: take in an event, do what a person asked, answer what a page
wants to know. Pages, in `app/pages`, read these structs and call these functions. A page never sends a `Request` itself and holds nothing.

## The journey of one change

Someone moves the brightness slider.

```
main     ui_slider()               returns the new value, 62
main     monitors_edit()           sets the copy on screen to 62, marked "on its way", and sends
                                   Request {REQUEST_EDIT, monitor 3, Edit {SETTING_BRIGHTNESS, 62}}
queue                              a slider move that still waits is replaced by this newer one
service  change_carry_out()        asks the rules, then
monitor    monitor_edit()          turns 62 into the value of the code: limits, scale, shared bits
monitor      register_write()      writes code 0x10 and remembers it
bus            ddc_set()           7 bytes on the wire, then the 50 ms the monitor needs
service  change_read_back()        reads again what rules_effect() says a change of brightness changes: nothing else
service  desk_publish()            Event {EVENT_SETTINGS, monitor 3, the values as they are now}
main     monitors_take()           replaces the copy, unless the user has moved the slider again since
```

`asusdisplay set brightness 62` takes the same road from `monitor_edit()` down. When the app is running, the tool hands the request to it
instead, because two programs talking to one monitor at once get each other's answers. The app then takes the road from `change_carry_out()`,
so its window shows the change as well.

## Where the hardware rules live

| Question | Answer |
|---|---|
| Which settings does this model have, on which code, with which choices? | a row in `monitor/catalog.c` |
| Is this setting left out of undo, copied to monitors of the same model, or asked about first? | a flag on that row |
| What else changes when I write this? How long does it take? | the table in `monitor/rules.c` |
| In which order are many values written? | `monitor/snapshot.c`, with the pauses from `monitor/rules.c` |
| Which codes must never be written by undo or a profile? | `rules_is_off_limits()` |
| Why can this setting not be changed now? | `Lock`, worked out in `monitor/monitor.c`. The sentence shown for it is the app's |
| How long must the bus rest after a message? | `bus/ddc.c`. It holds for every monitor, so it isn't a rule about ASUS |

If you find yourself comparing a code or a `SettingId` outside `src/monitor` to work around how a monitor behaves, the rule belongs in
`rules.c`. Outside `src/monitor` a `SettingId` is only named to say what a page or a shortcut is *about*.

## Errors, memory and state

**Errors.** A function that can fail returns `bool` or a pointer, and takes an `Err *` last in which it puts one sentence for the user. `fail()`
fills it in and returns `false`. There are no error codes, because no caller acts on more than "it failed" and every one shows the sentence.
Whoever can do something about a failure handles it; the rest passes it on. A monitor that fails a write is read once more, and if that fails too
`desk` looks for monitors again. Running out of memory ends the program.

**Memory.** Things of unknown size live in an `Arena`, and an arena belongs to whatever ends at the same moment as they do: a command, a frame, a
message, the list of monitors. There is no `free()` for single strings and no reference counting. A function that needs memory for its result takes
the arena as its first argument, so you can see at the call how long the result lasts.

**State.** State is in a struct that somebody owns and passes on. A variable at file scope that changes is allowed only where the system
itself has only one and calls back without telling us which: the connection to the display server, the window procedure, the child to stop when the
program ends. `src/PARTS` lists them all, and `make check` looks in the object files for any other.

## Hard cases

The design was tried on these before the code was written. Each has a test with the same name in `tests/service.c`.

**Dragging a slider.** The app sends a request for each step. A waiting request for the same setting is replaced, so the monitor gets the
newest value as fast as it can take one, and never falls behind. Answers carry the number of the last request the service had seen. While a newer
one is on its way the app ignores them, so the slider doesn't jump back.

**Changing the picture mode.** The rule for the mode says: reaches the whole picture, forget everything, ask for the mode until it reports the new
one, at most 700 ms. The visible part, Picture, is read first and published, then Colour, HDR and Gaming. Before each read the service looks whether
a request waits that makes the rest pointless, such as another mode, and stops there.

**A monitor stops answering.** The write fails, the read after it fails. `desk` closes the list and finds monitors anew. A monitor keeps its handle
and its notes for as long as the program runs, so a request that was queued before still means the same monitor, or none if it is gone. When one
that answered before is still silent after a second search, the app is told and shows it as lost, and the next change of displays starts again.

**The tool is used while the app runs.** The tool finds the app's socket and token in the runtime folder and sends its question. The server thread
passes it on as a request, so it waits its turn behind a slider drag instead of getting in between. If the app does not answer in time the tool
says so. It doesn't try the bus itself, since the app may be in the middle of a message.

**A program rule applies a profile.** `saved/program_rules` decides which rule matches, from a list of running programs and nothing else.
`autopilot` compares that with what it applied last and does nothing if it is the same. Otherwise `snapshot` writes the profile, and the values it
leaves become the baseline: an automatic change isn't something the user would want to be asked about when leaving.

**Quitting with Revert.** The baseline is in the service, so the app sends one request and waits for one event. The service puts back every monitor
that differs, and answers when it is done. The window stays and says so. Quitting while the monitor is silent ends after a time limit.

## Decisions

Each of these had an alternative that was turned down.

**One thread for all hardware**, not one per monitor and not a shared monitor behind a lock. The order of writes matters across monitors too: rules
copy a change to others of the same model, profiles go to several at once, and undo has to know what came last. One thread gives that order for
free. A thread each would make the first reading of a second monitor faster, but every one of those cases would need its own coordination.
A lock would make the window wait for the slowest monitor.

**Messages with copies**, not shared state. It costs a copy of a few kilobytes per answer. What it buys is that neither side can see a value that
is half changed, and each can be tested without the other.

**The baseline exists once, in the service.** The first version of this code also kept one in the app, by name, and the two could drift apart. Now every
published value brings its baseline along and the app only compares two numbers.

**Tables for what differs between monitors, code for what is done with them.** Nearly every new monitor is a row or a flag. The alternative, a
driver per model with functions to override, spreads one setting over many files and needs a call through a pointer to find out what happens.

**No interface for "a bus", "a window" or "a gadget".** Each has one implementation per system, chosen when building. Tests put in their own by
defining the same functions, which the linker then prefers over those in the library. A table of function pointers would do nothing for either.

**The same question and answer for both ways in.** `remote/query.h` defines what can be asked and what comes back. The tool runs a query on
monitors it opens itself or sends it to the app, gets the same `Answer` either way, and prints it with the same code. Before, each way had its
own code for each command.

**Immediate-mode widgets with an explicit `Ui`.** A page is a function that runs for every frame that is drawn, so there is no tree of
widgets to keep in step with the state. `Ui *` is passed along instead of being global. That is a word more per call, and it is what makes it possible to
test a page without a window.

**Our own renderer and window protocols.** The program would be shorter with a toolkit, and 30 times as large and 10 times slower to
start. The owner asked for a program close to the machine, and what it needs of each protocol is a small part of it.

**X-macros and designated initialisers for tables, no other macro magic.** A table should read like a table. Everything else is a function.

## What the build checks

`make check` runs, besides the tests:

- `tools/check_parts.py`: `#include` lines against the table in `src/PARTS`, and that no part has changeable state at file scope that isn't
  listed there;
- `make format-check`: the layout of the code, as `.clang-format` has it;
- `tests/repo_hygiene.py`: no build output, private data or leftovers in the repository.

Tests are programs in `tests`, one per part. `make check DEBUG=1` runs them with the address and undefined-behaviour checkers.
[`tests/fake`](../tests/fake/README.md) has monitors made of text files, for both systems, that behave like real ones down to the side effects.

## How to

**Add a setting.** Add its id and key to `SETTINGS` in `monitor/setting.h` and a row to `monitor/catalog.c`. The tool and the app have it from then on.
If writing it changes something else in the monitor, add that to `monitor/rules.c`.

**Add a monitor that behaves differently.** Start with `asusdisplay debug` from its owner. Most differences are a mask, a `NEED` or an `AVOID` on
a row.

**Add something the tool can ask.** A `QueryKind`, its member in `Query`, and a function in `remote/query.c`.

**Add something the app can do.** A `RequestKind` with its member in `service/channel.h`, a function in the part of the service that owns the
matter, and an action in the part of the app that shows it.
