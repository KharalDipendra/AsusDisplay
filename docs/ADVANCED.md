# Advanced

Command line, troubleshooting and how AsusDisplay talks to your monitor. For everyday use, the
[README](../README.md) is all you need.

## How it works

DisplayWidget Center doesn't use a special driver. It sends standard **DDC/CI** commands (VESA
MCCS) over the display cable, plus a set of ASUS-specific VCP codes (`0xDC`, `0xE0`–`0xFF`).
AsusDisplay sends the same commands:

- **Linux:** straight over `/dev/i2c-*` (just needs the `i2c-dev` kernel module; no ddcutil), with a
  native D-Bus `StatusNotifierItem` tray icon (`ksni`) that works on Wayland and X11 without GTK.
- **Windows:** through the built-in monitor API (`dxva2.dll`), with a native Win32 tray icon.

The app has no model list. It reads each monitor's capability report and the ASUS table version,
then shows the settings that monitor exposes. The GUI is pure Rust, rendered on the GPU with
[GPUI](https://gpui.rs/): no WebView, no Node, no .NET runtime. Closing the window frees the GPU
surface and leaves only the tray icon running.

The full code map, and how each setting was worked out, is in [PROTOCOL.md](PROTOCOL.md).

## Command line

Building the workspace also gives you `asusdisplay`, a CLI for scripts and keyboard shortcuts.

```sh
asusdisplay list                       # monitors
asusdisplay status                     # every supported setting and its value
asusdisplay get brightness
asusdisplay set brightness 40
asusdisplay set brightness +10         # relative
asusdisplay set mode fps               # GameVisual / Splendid mode
asusdisplay set uniform-brightness off # toggles take on / off / toggle
asusdisplay set input hdmi1
asusdisplay -d VG27 set contrast 75    # pick a monitor by index, model, serial or connector
asusdisplay -d all set brightness -10  # every monitor at once
asusdisplay profile save gaming        # save current settings to a named profile
asusdisplay profile apply gaming       # restore a saved profile
asusdisplay profile list               # list saved profiles
asusdisplay profile export gaming g.json # export profile JSON (compatible with DWC import)
asusdisplay firmware check             # check ASUS CDN for scalar/MCU updates (--download <dir>)
asusdisplay update                     # check, verify (SHA-256), and install the latest release (`--check` to only check)
asusdisplay color-report --out r.html  # fetch ProArt factory calibration report & export HTML/SVG
asusdisplay icc list                   # list installed .icc / .icm profiles (or `icc install <file>`)
asusdisplay dial status                # read ProArt CaliContrO MCA02 dial (`dial mode osd`, `dial vibration on`)
asusdisplay zenscreen                  # show ZenScreen battery (0xD5) & USB-PD status (0xD8/0xD9)
asusdisplay os info                    # OS displays, HDR state, themes, taskbar (`os hdr on`, `os rotate 90`, `os theme both dark`)
asusdisplay snap 7 0                   # snap active window into MultiFrame layout 7, zone 0
asusdisplay report                     # generate a markdown device report for GitHub issues
asusdisplay debug                      # list settings this monitor doesn't expose, and why
asusdisplay features                   # names, VCP codes and accepted values
asusdisplay --json list                # machine-readable JSON (works across list, status, get, firmware, color-report, os, etc.)
```

Brightness and the other sliders apply in about 0.2 s, so they work well bound to keyboard
shortcuts. Disruptive settings and values outside what the monitor advertises need `--force`.
`asusdisplay raw 0xE9` reads any VCP code and `asusdisplay raw 0xE9 1` writes it, without checks.

If you have an ASUS monitor light bar, you can control Front White and Back Aura RGB zones
independently (Linux hidraw and Windows HID):

```sh
asusdisplay lightbar status                 # read hardware state, firmware, overpower, and zones
asusdisplay lightbar front 60 5000          # front white: brightness 0-100, colour temp 2700-6500 K (`white` alias)
asusdisplay lightbar front-off              # turn off front white light only
asusdisplay lightbar rgb static 255 80 0    # back Aura RGB (static/breath/strobe/cycle/rainbow)
asusdisplay lightbar rgb-off                # turn off back Aura RGB only
asusdisplay lightbar preset Night           # apply a saved preset (e.g. Reading, Gaming, Night)
asusdisplay lightbar off                    # turn both zones off
```

Monitor capabilities are cached on disk (`caps_cache.json` in the config folder, keyed with
firmware version so firmware updates invalidate stale caches) so repeat runs start immediately;
pass `--no-cache` (or click **Rescan** in the GUI) to re-read from the monitor.
When `asusdisplay-gui` is already running in the tray, `asusdisplay get`, `set`, and
`profile apply` automatically route through its loopback daemon to skip re-enumeration, avoid
DDC/CI bus collisions, and keep GUI sliders in sync.

`asusdisplay-gui --tray` starts straight into the tray. `asusdisplay-gui --monitor 1 --page oled`
opens on the second monitor's OLED Care tab (also works when the app is already running in the tray).

### Keyboard shortcuts and status bars

Hyprland example (`hyprland.conf`):

```ini
bind = , XF86MonBrightnessUp, exec, asusdisplay -d all set brightness +5
bind = , XF86MonBrightnessDown, exec, asusdisplay -d all set brightness -5
```

Waybar custom module example:

```json
"custom/monitor": {
  "exec": "asusdisplay --json get brightness | jq -c '{text: (.current | tostring + \"%\"), tooltip: (.model + \": \" + .text)}'",
  "return-type": "json",
  "interval": 10,
  "on-scroll-up": "asusdisplay set brightness +5",
  "on-scroll-down": "asusdisplay set brightness -5",
  "on-click": "asusdisplay-gui"
}
```

## Troubleshooting

- **Nothing found:** turn on DDC/CI in the monitor's on-screen menu. Don't run DisplayWidget Center
  at the same time; DDC/CI doesn't like two programs talking to the monitor together.
- **Linux, nothing found with the NVIDIA proprietary driver:** add
  `options nvidia NVreg_RegistryDwords=RMUseSwI2c=0x01;RMI2cSpeed=100` to
  `/etc/modprobe.d/nvidia-i2c.conf` and reboot.
- **Linux, permission denied:** the udev rule in `linux/60-asusdisplay-i2c.rules` grants the
  logged-in user access to GPU I2C buses and ASUS USB HID accessories (Light Bar / ProArt Dial).
  The `.deb` and `./install.sh` install it automatically; AppImage users can run
  `./AsusDisplay-*.AppImage --setup-udev` once. If you already run `ddcutil`, its rule covers I2C
  as well.
- **Linux, `EBUSY` / bus busy:** another DDC tool or the `ddcci` kernel module (`ddcci-dkms`) is
  holding the monitor's I2C address. Close other DDC apps or unload `ddcci` (`sudo modprobe -r ddcci`).
- **Linux, window won't open / graphics errors:** AsusDisplay renders with Vulkan (falling back to
  OpenGL). Make sure Vulkan drivers are installed (`mesa-vulkan-drivers` on AMD/Intel, or your
  NVIDIA driver). On Wayland issues try `WAYLAND_DISPLAY= asusdisplay-gui` (X11 fallback); on
  hybrid-GPU laptops try `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/nvidia_icd.json`; inside a VM
  try `ZED_ALLOW_EMULATED_GPU=1`.
- **Reads fail now and then:** some monitors need more time between commands. Try `--sleep-mult 2`.

## Adding your device

1. Click **Copy report** in the app's Settings page, or run `asusdisplay report > report.md`, and
   attach it to a GitHub issue.
2. For a setting that reads wrong or `unknown`: run `asusdisplay raw 0xNN`, change it in the
   monitor's OSD, run it again, and note which value moved.
3. Add or fix entries in `src/features.rs`, run `cargo test`, and open a PR. Mention which settings
   you checked on the real monitor.
