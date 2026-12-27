> [!WARNING]
> **Experimental Test Branch (`AssemblyDisplay`)** — This branch contains an experimental **pure x86-64 MASM assembly** rewrite of AsusDisplay for Windows (`asm/`, `build.ps1`) built for performance testing and benchmarking. It is **not** intended for daily or production use and is Windows x86-64 only.
>
> For stable releases (Windows & Linux), switch back to [`main`](https://github.com/KharalDipendra/AsusDisplay/tree/main) or download from [Releases](https://github.com/KharalDipendra/AsusDisplay/releases).
>
> **Quick test build (Windows x64 with Visual Studio MSVC / `ml64.exe` + Windows SDK):**
> ```powershell
> .\build.ps1                 # ~0.37s clean build -> bin\asusdisplay-gui.exe (129.5 KB), bin\asusdisplay.exe (35.5 KB), bin\asm_bench.exe
> .\bin\asusdisplay-gui.exe   # Direct2D + DirectWrite zero-CRT GUI
> .\bin\asusdisplay.exe list  # Zero-CRT DDC/CI CLI
> .\bin\asm_bench.exe         # Microbenchmark suite (0 heap allocs)
> ```

<p align="center">
  <img src="gui/assets/icon.png?v=2" width="128" alt="AsusDisplay app icon">
</p>

<h1 align="center">AsusDisplay</h1>

<p align="center">
  <a href="https://github.com/KharalDipendra/AsusDisplay/releases"><img src="https://img.shields.io/github/v/release/KharalDipendra/AsusDisplay?label=release" alt="Latest release"></a>
  <a href="https://github.com/KharalDipendra/AsusDisplay/releases"><img src="https://img.shields.io/github/downloads/KharalDipendra/AsusDisplay/total" alt="Total downloads"></a>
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

It's free and open source, lightweight, with no account and no telemetry.

## What it can do

- **Brightness, contrast & Picture Compare:** instant sliders, Same-Model Mode Sync across paired displays, hold-to-compare snapshots, and OS HDR toggling (Windows & KDE Plasma).
- **GameVisual and Splendid picture modes:** FPS, Racing, Cinema, sRGB, Scenery, ProArt presets (including PQ/HLG & DICOM), and customizable shortcuts.
- **Gaming settings:** HDR mode, Adaptive-Sync / VRR, ELMB, Shadow Boost, Dynamic Dimming, Variable Overdrive, and GamePlus crosshair, timer and FPS counter.
- **OLED care:** panel usage time, Neo Proximity Sensor, idle dimming (dims without triggering DisplayPort sleep), **Target Mode** click-through dimmer veil (Windows), pixel cleaning, screen move, uniform brightness, logo/taskbar detection, and quick screen standby from the tray.
- **Colour:** Display Color Space (Wide Gamut / sRGB / DCI-P3), colour temperature, gamma, RGB gain, 6-axis saturation & hue, and ProArt **Factory Color Calibration Reports** (with printable HTML+SVG export) plus built-in `.icc`/`.icm` profile installation.
- **Input switching, System & Spatial:** HDMI / DisplayPort / USB-C / SDI switching, KVM, picture-in-picture, mute, power LED, key locks, auto input detection, OSD timeout & transparency, full virtual OSD remote, plus **AirVision / XREAL R1 Dock** spatial controls.
- **HotKeys & Gamepad EZ-OSD:** 21 customizable global shortcuts (Windows & X11; use the CLI on Wayland), cursor-monitor targeting (Windows & Hyprland), conflict detection, keyboard EZ-OSD navigation (Windows), and controller EZ-OSD (`LB+RB+LT+RT`, XInput / Linux joystick).
- **Profiles & automation:** save, import and export DisplayWidget Center profiles, switch automatically per app (**AppSync**, with foreground-monitor filtering on Windows) or by **Day/Night Schedule**.
- **Peripherals & portable displays:** dual-zone **ASUS Light Bar** (Front White + Back Aura RGB, 7 presets, AppSync/Schedule/standby auto-off), **ProArt CaliContrO MCA02** USB HID Dial (`0b05:1ce0`), and **ZenScreen** battery / USB-PD charging automation.
- **Themes, languages & updates:** 6 UI themes (Rosé Pine, Rosé Pine Light, ROG, Standard, ProArt, Auto), configurable text rendering (Grayscale / Subpixel / Auto), 12 navigation languages (with optional monitor OSD language sync), OS rotation (Windows, X11, KDE, Hyprland; including pivot auto-rotate), Windows taskbar auto-hide, OS light/dark theme toggle (Windows, GNOME, KDE), ASUS CDN **Firmware** checks, and built-in **auto-updates** (SHA-256 verified).

## Why AsusDisplay?

| | AsusDisplay | ASUS DisplayWidget Center | Twinkle Tray / ddcutil |
|---|---|---|---|
| **OS** | Linux & Windows | Windows only | Windows or Linux |
| **Footprint** | ~9–15 MB download (~22 MB GUI, ~2 MB CLI, Rust / GPUI) | ~600 MB (.NET + PyTorch) | Electron / CLI |
| **GameVisual, GamePlus, OLED Care, ProArt** | Yes | Yes | No (standard MCCS only) |
| **HotKeys, Dial, Light Bar, ZenScreen** | Yes | Yes | No |
| **AppSync, Schedules, OLED Idle Dim & Target Mode** | Yes | No idle dim / schedule | Schedules / brightness only |
| **Account / Telemetry** | None | Yes | None |

The app asks your monitor what it supports and only shows those settings, so you won't see
controls your monitor doesn't have.

<table>
  <tr>
    <td><img src="docs/images/gui-oled.png" alt="OLED Care page showing panel usage time, Target Mode, and OLED protection toggles"></td>
    <td><img src="docs/images/gui-gaming.png" alt="Gaming page showing Adaptive-Sync / VRR, Overdrive, and GamePlus controls"></td>
  </tr>
  <tr>
    <td align="center"><em>OLED Care &amp; Target Mode</em></td>
    <td align="center"><em>Adaptive-Sync / VRR &amp; GamePlus</em></td>
  </tr>
  <tr>
    <td><img src="docs/images/gui-hotkeys.png" alt="HotKeys page showing 21 global shortcuts, conflict detection, and Gamepad EZ-OSD"></td>
    <td><img src="docs/images/gui-profiles.png" alt="Profiles page showing Saved Profiles, Day/Night Schedule, and AppSync"></td>
  </tr>
  <tr>
    <td align="center"><em>Global HotKeys &amp; EZ-OSD</em></td>
    <td align="center"><em>Profiles, Day / Night Schedule &amp; AppSync</em></td>
  </tr>
  <tr>
    <td colspan="2" align="center"><img src="docs/images/gui-settings.png" width="460" alt="Settings page showing theme, language, brightness sync, idle dimming, and diagnostics"></td>
  </tr>
  <tr>
    <td colspan="2" align="center"><em>Themes, Languages &amp; Settings</em></td>
  </tr>
</table>

## Supported monitors

It doesn't rely on a model allowlist. Like DisplayWidget Center, the app reads what each monitor
supports (with a few fallbacks and quirks for specific models), so any ASUS monitor that works with
DisplayWidget Center should work here: ROG Strix, ROG Swift, TUF Gaming, ProArt, ZenScreen and the
rest of the ASUS range.

| Monitor | Tested |
|---|---|
| ROG Strix XG27ACDMS (QD-OLED) | yes |
| ROG Strix XG27AQDMES (OLED) | yes |
| ROG Swift OLED PG32UCDP (WOLED) | yes |
| TUF Gaming VG27AQL1A (IPS) | yes |
| TUF Gaming VG259QM5A (Fast IPS) | yes |
| ProArt Display 6K PA32QCV (IPS) | yes |
| Other ASUS monitors | should work, please tell me |
| Other brands | basic controls only (brightness, contrast, input, colour) |

Tried it on a monitor that isn't listed? [Open an issue](https://github.com/KharalDipendra/AsusDisplay/issues) and say how it went, even if
it just works. **Copy report** in the app's Settings page copies everything I need.

<p align="center">
  <img src="docs/images/gui-vg27.png" width="820" alt="AsusDisplay showing the settings of an ASUS TUF Gaming VG27AQL1A monitor">
  <br><em>A different monitor gets a different set of pages.</em>
</p>

## Install

<!-- DOWNLOAD_LINKS_START -->
Latest release: **[v1.2.1](https://github.com/KharalDipendra/AsusDisplay/releases/tag/v1.2.1)**

| Platform | Download | Notes |
|---|---|---|
| **Windows (Installer)** | [`AsusDisplay-1.2.1-Setup-x86_64.exe`](https://github.com/KharalDipendra/AsusDisplay/releases/download/v1.2.1/AsusDisplay-1.2.1-Setup-x86_64.exe) | Recommended for most Windows users |
| **Windows (Portable)** | [`asusdisplay-v1.2.1-windows-x86_64.zip`](https://github.com/KharalDipendra/AsusDisplay/releases/download/v1.2.1/asusdisplay-v1.2.1-windows-x86_64.zip) | GUI + CLI binaries |
| **Debian / Ubuntu** | [`asusdisplay_1.2.1_amd64.deb`](https://github.com/KharalDipendra/AsusDisplay/releases/download/v1.2.1/asusdisplay_1.2.1_amd64.deb) | Sets up `i2c-dev` + udev automatically |
| **Linux (AppImage)** | [`AsusDisplay-1.2.1-x86_64.AppImage`](https://github.com/KharalDipendra/AsusDisplay/releases/download/v1.2.1/AsusDisplay-1.2.1-x86_64.AppImage) | Portable (glibc 2.35+, no `libfuse2` needed) |
| **Linux (Tarball)** | [`asusdisplay-v1.2.1-linux-x86_64.tar.gz`](https://github.com/KharalDipendra/AsusDisplay/releases/download/v1.2.1/asusdisplay-v1.2.1-linux-x86_64.tar.gz) | Extract & run `./install.sh` |
<!-- DOWNLOAD_LINKS_END -->

Or browse all releases on [Releases](https://github.com/KharalDipendra/AsusDisplay/releases), or build from source below.

Once installed, AsusDisplay checks GitHub Releases for updates automatically (can be toggled in Settings) and can update itself in-place on Windows (installer or portable) and Linux (AppImage, `.deb`, or tarball), or via `asusdisplay update`.

### Windows

1. Download the Windows installer or portable zip above.
2. Or build from source with [Rust](https://rustup.rs) (1.88+) and Visual Studio Build Tools (**Desktop
   development with C++**):
   ```powershell
   git clone https://github.com/KharalDipendra/AsusDisplay
   cd AsusDisplay
   cargo build --release --workspace
   .\target\release\asusdisplay-gui.exe
   ```

You can keep DisplayWidget Center installed, just don't run both at the same time.

### Linux

**Debian / Ubuntu / Linux Mint:** download the `.deb` above and install it (sets up the `i2c-dev`
module and udev permissions automatically):

```sh
sudo apt install ./asusdisplay_1.2.1_amd64.deb
```

**AppImage (any distro, glibc 2.35+):** download the AppImage above, make it executable, and run
`--setup-udev` once so your user can talk to `/dev/i2c-*` (skip `--setup-udev` if you already use
`ddcutil`):

```sh
chmod +x AsusDisplay-1.2.1-x86_64.AppImage
./AsusDisplay-1.2.1-x86_64.AppImage --setup-udev
./AsusDisplay-1.2.1-x86_64.AppImage
```

You can also run the bundled CLI with `./AsusDisplay-1.2.1-x86_64.AppImage --cli list`.

**Other distros (tarball):** download the `.tar.gz` above, extract it, and run `./install.sh`.

**NixOS:** run directly with `nix run github:KharalDipendra/AsusDisplay` (enable
`hardware.i2c.enable = true;` for DDC/CI permissions).

**Build from source (Arch):**

```sh
sudo pacman -S --needed rust base-devel vulkan-icd-loader libxkbcommon libxkbcommon-x11 libxcb wayland fontconfig dbus

git clone https://github.com/KharalDipendra/AsusDisplay
cd AsusDisplay
cargo build --release --workspace
./linux/install.sh
```

On other distros, install Rust (1.88+) plus your distro's Vulkan, xkbcommon, xcb, Wayland,
fontconfig and D-Bus development packages, then run the same steps. `./linux/install.sh` installs
the binaries, desktop entry, icon, `i2c-dev` config and udev rule (which grants the logged-in user
access to GPU I2C buses and ASUS USB HID accessories).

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
Linux, check that `i2c-dev` is loaded and the udev rule is installed. More fixes, including NVIDIA
on Linux, are in [troubleshooting](docs/ADVANCED.md#troubleshooting).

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
