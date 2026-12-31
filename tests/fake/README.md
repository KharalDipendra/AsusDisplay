# Simulated monitors

Run the real programs without hardware. On Linux `i2c.c` is a library for `LD_PRELOAD` that answers for `/dev/i2c-N`, `/dev/hidrawN` and the
parts of `/sys/class` the programs look at. It speaks real DDC/CI packets, so everything above the kernel is tested as shipped. On Windows
`dxva2.c` takes the place of the system's `dxva2.dll`; its first lines say how to build and use it.

```sh
cc -std=gnu11 -O2 -Wall -Wextra -shared -fPIC tests/fake/i2c.c -o /tmp/fake.so
mkdir /tmp/desk && cp tests/fake/monitors/pg27aqdm.mon tests/fake/monitors/xg27uq.mon /tmp/desk
FAKE_MONITORS=/tmp/desk LD_PRELOAD=/tmp/fake.so build/linux/asusdisplay status
```

Work on a copy: writes change the files. `FAKE_MONITORS` names a folder with one text file per device:

| File | Device |
|---|---|
| `NAME.mon` | a monitor |
| `NAME.bar` | a USB light bar (0b05:1ac8), Linux only |
| `NAME.dial` | a ProArt dial (0b05:1ce0), Linux only |
| `power` | mains and batteries of the computer, Linux only |

The library also writes two things there: `writes.log` with every value sent to a device, and `.sys`, the folder that stands in for
`/sys/class`. `.sys` is made again whenever a connector, bus or name in the files has changed.

`FAKE_NO_WAIT=1` makes every sleep of the program return at once, for tests that run hundreds of commands. Leave it out to measure time.
A program built with the address checker needs `ASAN_OPTIONS=verify_asan_link_order=0` as well.

## Format

One setting per line: a keyword, one space or more, and the value up to the end of the line. Spaces around the value are dropped. Empty lines
and lines that start with `#` are ignored. Unknown keywords are ignored. Lines may come in any order. Numbers are decimal, or hex with `0x`.
Text is UTF-8.

### Monitors (`.mon`)

| Line | Meaning | When missing |
|---|---|---|
| `manufacturer AUS` | three capital letters of the EDID | `AUS` |
| `name ROG XG27UQ` | model name in the EDID, 13 bytes at most | the EDID has no name |
| `serial L5LMTF012345` | serial number in the EDID, 13 bytes at most | the EDID has no serial number |
| `connector DP-1` | as the system calls it. `none`: only an I2C adapter is seen (Linux) | `none` |
| `bus 5` | I2C bus: `/dev/i2c-5` | `0` |
| `link aux` | `aux`: the bus is listed under the connector, as for DisplayPort. `ddc`: the connector has a `ddc` link, as for HDMI | by connector name |
| `adapter NVIDIA i2c adapter 5` | name of the I2C adapter | `AMDGPU DM aux hw bus N` |
| `edid sysfs` | `sysfs`: the system knows the EDID. `i2c`: only the monitor does, at address 0x50. `none`: nobody does | `sysfs` |
| `caps (prot(monitor)...)` | the capabilities string, on one line | the monitor does not answer capabilities requests |
| `vcp DC 14 32` | VCP code (always two hex digits, no `0x`), current value, maximum | |
| `fault ...` | something that goes wrong, see below. May be repeated | |

A code without a `vcp` line gets the reply "unsupported", like on a real monitor, and a write to it changes nothing.
A write to a code with a `vcp` line replaces the current value in the file, without checking it against the maximum.
Nothing else changes by itself: a monitor file is a table of values, not a model of the firmware.

| Fault | What happens |
|---|---|
| `fault no-reply` | DDC/CI is off in the monitor's menu: every request fails. The EDID can still be read |
| `fault off` | nobody answers on the bus, not even with an EDID |
| `fault bad-checksum N` | every Nth reply has a wrong checksum |
| `fault empty-reply N` | every Nth reply is the "not ready" message `6E 80 BE` |
| `fault slow MS` | every reply takes this long |
| `fault not-ready MS` | a reply read sooner than this after the request is the "not ready" message |
| `fault unsupported DC` | this code is refused although it has a `vcp` line. Writes to it are lost |
| `fault denied` | opening the bus fails with "permission denied" |
| `fault missing` | the `/dev` node does not exist |
| `fault busy` | another driver holds the address |

`denied`, `missing` and `busy` are about Linux device nodes. A Windows stand-in may ignore them.

### Light bars (`.bar`)

`hidraw 3` (device number), `serial`, `model`, `firmware`, `overpower 0`, `white COOL WARM` (duty of the front light),
`rgb EFFECT R G B` (0 = off, 1 static, 2 breath, 3 strobe, 4 cycle, 5 rainbow). Faults: `no-reply`, `denied`.

### Dials (`.dial`)

`hidraw 4`, `serial`, `firmware`, `uuid 0011223344556677`, `mode 3` (1 Microsoft, 2 ASUS, 3 monitor menu, 4 calibration), `vibration 1`,
`input 0B 01 00 00 00` (an input report that waits in the device when it is opened; may be repeated). Faults: `no-reply`, `denied`.

### Power (`power`)

`mains 1` (plugged in or not) and `battery 57` (percent).

## writes.log

One line per value written, in order: the file name without its ending, then what was written.

```
xg27uq DC 14
lightbar 35 01 00 00 01 00 00 01 40 72
dial 03 02
```

Monitors: VCP code in hex, value in decimal. Light bars: the first ten bytes after the report number. Dials: setting and value.

## Monitors in this folder

| File | What it stands for |
|---|---|
| `pg27aqdm` | ROG gaming OLED with the current ("new") code table |
| `xg27aqdmes` | ROG OLED with colour spaces and ELMB in the private codes |
| `xg27uq` | ROG monitor with the old DisplayWidget code layout |
| `xg27acs` | ROG LCD, current table, KVM |
| `vg27aq1a` | TUF gaming, legacy table |
| `pa32ucxr` | ProArt with presets, nits and a serial number for the factory report |
| `mb16ahp` | ZenScreen with a battery, no private modes for gaming |
| `pg49wcd` | does not answer capabilities requests: the program has the string built in |
| `u2723qe` | not an ASUS monitor |
| `unnamed` | no name and no serial number, and the EDID comes from the monitor itself |

The strings and values come from the program's own tests and tables. Only `xg27uq` and `xg27aqdmes` are
recordings: their owners sent in the capabilities and most values. All serial numbers are made up.

`lightbar.bar`, `dial.dial` and `power` are a light bar, a dial and the power supply of a laptop.
