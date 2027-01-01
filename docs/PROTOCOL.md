# Unmapped ASUS DisplayWidget Center Hardware Reference

Implemented VCP codes and bitmasks live in `src/protocol/catalog.rs`. Which model gets what (category, product line, trust, quirks, stand-in capabilities) is data: edit `data/monitors.json`, then run `cargo run --example pack_monitors` to update `assets/monitors.bin`.
This file records only reverse-engineered DWC protocol details **not yet mapped in code**.

## Unmapped `ToggleSettings2` (VCP `0xFD`) bits

| Bit | Gaming / OLED | ProArt / other |
|---|---|---|
| `0x0002` | *(mapped: `ascr`)* | Dolby Vision |
| `0x0004` | *(mapped: `sniper`)* | *(mapped: `preset-lock`)* / Export photos |
| `0x0008` | *(mapped: `screen-saver`)* | Screen center |
| `0x0010` | *(mapped: `pixel-cleaning`)* | Instant transparent |
| `0x0020` | *(mapped: `auto-logo-brightness`)* | Brightness boost |
| `0x0080` | Clear Pixel / Screen Protection | Stabilizer / Sensor calibration |
| `0x0100` | *(mapped: `uniformity-compensation`)* | Spatial anchor |
| `0x0200` | AI GameVisual / MOBA map helper | Inner brightness |
| `0x0400` | Inner color temperature | *(mapped: `spatial-lock`)* |
| `0x0800` | *(mapped: `taskbar-detection`)* | Ambient brightness |
| `0x1000` | *(mapped: `boundary-detection`)* | Ambient color temperature |

## Unmapped VCP codes & caps tokens (do not write blindly on live hardware)

- `0x5F` (`HDRAdjustment`), `0x61` (`DisplayPortStream`), `0xFA` (`CustomizedSetting`), `0xF7`, `0xDD`.
- `0xFC` (`ToggleSettings1`, ROG new-table): bits `0x01`/`0x02`/`0x04`/`0x10` are mapped in `src/protocol/catalog.rs`; unmapped low-byte bit `0x08` = Audio Mute (use standard MCCS `0x8D` instead) and higher bits vary by model.
- Safe probing on hardware: `asusdisplay raw 0xNN`, change setting in OSD, read `0xNN` again.

## Old DisplayWidget layout (ROG XG27UQ)

ROG monitors made for the older "ASUS DisplayWidget" app reuse the private codes with different meanings, and `0xEF` isn't an ASUS vendor ID there.
The mapped codes are in `old_layout_features` in `src/protocol/catalog.rs`. The most dangerous to mix up:

| Code | Old layout | Current layout |
|---|---|---|
| `0xE9` | Key lock (0/1) | OSD timeout / transparency |
| `0xEA` | Power indicator (0/1) | FPS counter |
| `0xEB` | Power key lock (0/1) | OSD remote |
| `0xEC` | Crosshair | Reset Mode |
| `0xF3` | Dynamic dimming (0/1) | KVM |
| `0xF4` | USB hub in standby (0/1) | PIP/PBP layout |

These five 0/1 switches come from DisplayWidget 4.0.0.461, which shows each one when the monitor lists its code, and from the XG27UQ manual. They read back on an XG27UQ but nobody has confirmed a write yet. Undo, compare and profiles never write the locks, power indicator or USB hub.

Known but left unmapped: `0xF5` / `0xF7` are Sniper and Sniper Night Vision and `0xF9` is Dynamic Crosshair, none of them listed by the XG27UQ. It does list `0xE6` and `0xF2`, whose meaning is unknown.

`0x95`/`0x96` are the crosshair position and `0x97`/`0x98` the timer and FPS position (shared), confirmed on an XG27UQ. DisplayWidget waits 300 ms after a `0xEC` or `0xF6` write, then re-reads their values and limits.

Writing one setting changes others, so restoring a profile or undoing has to follow this order (`apply_vcp_batch`):

1. GameVisual (`0xDC`), then Blue Light Filter (`0xF0`). Turning Blue Light on loads Racing's defaults (XG27UQ manual).
2. Dynamic Dimming (`0xF3`) before ASCR (`0xE4`), which it forces off (XG27UQ manual).
3. Crosshair, timer and FPS counter, the ones to turn off first. DisplayWidget re-reads the other two after changing one.
4. Their positions, 300 ms later.

The crosshair limit depends on which crosshair is on. With a Target Point on, the XG27UQ reports 3824 x 2141 and that is where it ends. With Red Dial on it reports 3722 x 2042, but its own menu goes to 3774 x 2094, so the app adds 52 for both Dials (`old_crosshair_extra`). Red / Green Crosshair haven't been measured, nor whether the monitor accepts a DDC/CI write past the limit it reports.
