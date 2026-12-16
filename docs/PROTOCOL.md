# Unmapped ASUS DisplayWidget Center Hardware Reference

Implemented VCP codes, bitmasks, and product-line tables live in `src/protocol/catalog.rs` and `src/protocol/caps.rs`.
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

- `0x5F` (`HDRAdjustment`), `0x61` (`DisplayPortStream`), `0xE9` (`OSDSettings`, unused by DWC), `0xFA` (`CustomizedSetting`), `0xF7`, `0xDD`.
- `0xFC` (`ToggleSettings1`): DWC never reads or writes individual bits; caps low-byte bits `0x08` = Audio Mute, `0x10` = Auto Source Detection.
- `0xDC` caps high-byte tokens `0x0100`, `0x0200` (meaning unknown).
- Safe probing on hardware: `asusdisplay raw 0xNN`, change setting in OSD, read `0xNN` again.
