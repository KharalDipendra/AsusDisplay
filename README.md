<p align="center">
  <img src="gui/assets/icon.png?v=2" width="128" alt="AsusDisplay app icon">
</p>

<h1 align="center">AsusDisplay</h1>

<p align="center">
  <a href="https://github.com/KharalDipendra/AsusDisplay/releases"><img src="https://img.shields.io/github/v/release/KharalDipendra/AsusDisplay?label=download" alt="Latest release"></a>
  <a href="https://github.com/KharalDipendra/AsusDisplay/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/KharalDipendra/AsusDisplay/ci.yml?label=CI" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/KharalDipendra/AsusDisplay" alt="License"></a>
</p>

<p align="center">
  <b>A free ASUS DisplayWidget Center alternative for Linux and Windows.</b><br>
  Control your ASUS monitor from your desktop: brightness, GameVisual modes, HDR, OLED care,
  GamePlus, colour and input.
</p>

<p align="center">
  <img src="docs/images/gui-xg27.png" width="820" alt="AsusDisplay changing the picture settings of an ASUS ROG Strix XG27ACDMS OLED monitor">
</p>

ASUS only makes DisplayWidget Center for Windows, and there's no ASUS monitor software for Linux at
all. AsusDisplay does the same job on both. You change your monitor's settings from a normal app
window instead of the joystick and on-screen menu.

It's free and open source, a few MB, with no account and no telemetry.

## What it can do

- **Brightness and contrast** sliders that change instantly.
- **GameVisual and Splendid picture modes:** FPS, Racing, Cinema, sRGB and the rest, one click away.
- **Gaming settings:** HDR mode, Adaptive-Sync / VRR, Shadow Boost, Variable Overdrive, and the
  GamePlus crosshair, timer and FPS counter.
- **OLED care** for ROG OLED monitors: panel usage hours, idle dimming (dims without triggering
  DisplayPort sleep), pixel cleaning, screen move, uniform brightness, logo and taskbar detection,
  plus quick screen standby from the tray.
- **Colour:** colour temperature, gamma, red/green/blue gain and saturation.
- **Input switching** between HDMI, DisplayPort and USB-C, plus KVM, picture-in-picture and a
  virtual OSD remote on monitors that have them.
- **Profiles & automation:** save your settings, switch by app (AppSync), or schedule brightness
  and profiles by time of day.
- **Tray icon & shortcuts:** close the window and change brightness, GameVisual modes, HDR modes,
  inputs or profiles from the system tray. Optional global hotkeys on Windows (`Ctrl+Alt+Up/Down`,
  `C`, `F`, `K`) and scroll-to-dim on Linux.
- **Several monitors** at once, each in its own tab, with relative brightness sync across displays
  (keeps per-monitor offsets intact).
- **ASUS monitor light bars** (Linux and Windows).

## Why AsusDisplay?

| | AsusDisplay | ASUS DisplayWidget Center | Twinkle Tray / ddcutil |
|---|---|---|---|
| **OS** | Linux & Windows | Windows only | Windows or Linux |
| **Footprint** | ~5 MB native Rust (GPUI) | ~600 MB (.NET + PyTorch) | Electron / CLI |
| **GameVisual, GamePlus, OLED Care, ProArt** | Yes | Yes | No (standard MCCS only) |
| **AppSync, Day/Night Schedule & OLED Idle Dim** | Yes | AppSync only | Schedules / brightness only |
| **Account / Telemetry** | None | Yes | None |

The app asks your monitor what it supports and only shows those settings, so you won't see
controls your monitor doesn't have.

<table>
  <tr>
    <td><img src="docs/images/gui-oled.png" alt="OLED Care page showing panel usage hours and OLED protection toggles"></td>
    <td><img src="docs/images/gui-gaming.png" alt="Gaming page showing Adaptive-Sync / VRR and GamePlus controls"></td>
  </tr>
  <tr>
    <td align="center"><em>OLED Care &amp; panel usage hours</em></td>
    <td align="center"><em>Adaptive-Sync / VRR &amp; GamePlus</em></td>
  </tr>
  <tr>
    <td><img src="docs/images/gui-profiles.png" alt="Profiles page showing Saved Profiles, Day/Night Schedule, and AppSync"></td>
    <td><img src="docs/images/gui-settings.png" alt="Settings page showing brightness sync, global hotkeys, and DDC/CI timing"></td>
  </tr>
  <tr>
    <td align="center"><em>Profiles, Day / Night Schedule &amp; AppSync</em></td>
    <td align="center"><em>Multi-monitor sync, hotkeys &amp; settings</em></td>
  </tr>
</table>

## Supported monitors

There's no model list. Like DisplayWidget Center, the app reads what each monitor supports, so any
ASUS monitor that works with DisplayWidget Center should work here: ROG Strix, ROG Swift, TUF
Gaming, ProArt, ZenScreen and the rest of the ASUS range.

| Monitor | Tested |
|---|---|
| ROG Strix XG27ACDMS (QD-OLED) | yes |
| TUF Gaming VG27AQL1A (IPS) | yes |
| Other ASUS monitors | should work, please tell me |
| Other brands | basic controls only (brightness, contrast, input, colour) |

Tried it on a monitor that isn't listed? [Open an issue](../../issues) and say how it went, even if
it just works. **Copy report** in the app's Settings page copies everything I need.

<p align="center">
  <img src="docs/images/gui-vg27.png" width="820" alt="AsusDisplay showing the settings of an ASUS TUF Gaming VG27AQL1A monitor">
  <br><em>A different monitor gets a different set of pages.</em>
</p>

## Install

Prebuilt binaries are on the [Releases](../../releases) page once tagged, or you can build from source.

### Windows

1. Download `AsusDisplay-*-Setup-x86_64.exe` (installer) or `asusdisplay-*-windows-x86_64.zip`
   (portable) from [Releases](../../releases).
2. Or build from source with [Rust](https://rustup.rs) and Visual Studio Build Tools (**Desktop
   development with C++**):
   ```powershell
   git clone https://github.com/KharalDipendra/AsusDisplay
   cd AsusDisplay
   cargo build --release --workspace
   .\target\release\asusdisplay-gui.exe
   ```

You can keep DisplayWidget Center installed, just don't run both at the same time.

### Linux

**Debian / Ubuntu:** download the `.deb` from [Releases](../../releases) and install it (sets up
the `i2c-dev` module and udev permissions automatically):

```sh
sudo apt install ./asusdisplay_*_amd64.deb
```

**Other distros (tarball):** download `asusdisplay-*-linux-x86_64.tar.gz` from
[Releases](../../releases), extract it, and run `./install.sh`.

**NixOS:** run directly with `nix run github:KharalDipendra/AsusDisplay` (enable
`hardware.i2c.enable = true;` for DDC/CI permissions).

**Build from source (Arch):**

```sh
sudo pacman -S --needed rust base-devel vulkan-icd-loader libxkbcommon libxkbcommon-x11 wayland

git clone https://github.com/KharalDipendra/AsusDisplay
cd AsusDisplay
cargo build --release --workspace
./linux/install.sh
```

On other distros, install Rust plus your distro's Vulkan, xkbcommon and Wayland packages, then run
the same steps. `./linux/install.sh` installs the binaries, desktop entry, icon, `i2c-dev` config
and udev rule (which grants the logged-in user access to GPU I2C buses only).

AsusDisplay is now in your app menu.

## FAQ

### Does ASUS DisplayWidget Center work on Linux?

No, ASUS only releases it for Windows. AsusDisplay is the Linux alternative, and it runs on Windows
too.

### Is it safe for my monitor?

It sends the same standard monitor commands (DDC/CI) that DisplayWidget Center sends. Disruptive
actions like pixel cleaning or resetting your settings always ask first.

### My monitor doesn't show up

Turn on DDC/CI in the monitor's on-screen menu, and close DisplayWidget Center if it's running. On
Linux, check you did the step above. More fixes, including NVIDIA on Linux, are in
[troubleshooting](docs/ADVANCED.md#troubleshooting).

### A monitor went missing after a graphics driver crash or update

Click **Rescan** in the title bar. On Windows the app usually finds it again by itself.

### Can I control my monitor from the command line or a keyboard shortcut?

Yes, there's a command-line tool too. See [docs/ADVANCED.md](docs/ADVANCED.md).

## About this project

AsusDisplay was built with substantial help from AI:

- **Protocol.** The monitor commands were reverse engineered by decompiling ASUS DisplayWidget
  Center and tracing which command each setting sends.
- **Code.** AI helped write the library, the command-line tool and the desktop app.

All AI output is reviewed personally before being committed. The monitors I own were tested on real
hardware; support for other models relies on community testing and feedback, so bug reports and
PRs are very welcome.

No ASUS code is included in this repository. This project is not affiliated with, authorised by, or
endorsed by ASUS. "ASUS", "ROG", "TUF" and "ProArt" are trademarks of their owner.

## License

MIT, see [LICENSE](LICENSE).
