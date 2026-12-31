# Advanced

Run `asusdisplay --help`, `asusdisplay <subcommand> --help`, or `asusdisplay features` for the live CLI reference. Unmapped reverse-engineered VCP codes are in [PROTOCOL.md](PROTOCOL.md), and a tour of the source in [ARCHITECTURE.md](ARCHITECTURE.md).

## Desktop integration snippets

Hyprland (`hyprland.conf`):

```ini
bind = , XF86MonBrightnessUp, exec, asusdisplay -d all set brightness +5
bind = , XF86MonBrightnessDown, exec, asusdisplay -d all set brightness -5
```

Waybar custom module:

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

- **Nothing found:** enable DDC/CI in the monitor OSD and close DisplayWidget Center.
- **Linux + NVIDIA proprietary driver:** add `options nvidia NVreg_RegistryDwords=RMUseSwI2c=0x01;RMI2cSpeed=100` to `/etc/modprobe.d/nvidia-i2c.conf` and reboot.
- **Linux permission denied:** install `linux/60-asusdisplay-i2c.rules` (automatic in `.deb` and `./linux/install.sh`; AppImage: `./AsusDisplay-*.AppImage --setup-udev`).
- **Linux `EBUSY`:** close other DDC tools or unload `ddcci` (`sudo modprobe -r ddcci`).
- **Linux window doesn't open:** the app needs no graphics driver, but it does need a font: install one such as DejaVu Sans if it says "no font found on this system". It uses Wayland where it can; `WAYLAND_DISPLAY= asusdisplay-gui` makes it use X11.
- **Linux updates, firmware checks or factory reports fail:** install `curl`.
- **Intermittent read failures:** try `--sleep-mult 2`.

## Reporting a new monitor

Run `asusdisplay report > report.md` (or **Copy report** in Settings) and attach it to a GitHub issue.
