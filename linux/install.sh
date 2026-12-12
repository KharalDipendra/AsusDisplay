#!/usr/bin/env sh
set -eu

# Installs AsusDisplay binaries, desktop entry, icon, and Linux I2C permissions.
# Works both from a release tarball and from a source checkout after `cargo build --release --workspace`.

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
if [ -x "$SCRIPT_DIR/asusdisplay" ] && [ -x "$SCRIPT_DIR/asusdisplay-gui" ]; then
    ROOT="$SCRIPT_DIR"
    BIN_DIR="$SCRIPT_DIR"
    ICON_PATH="$SCRIPT_DIR/icon.png"
elif [ -x "$SCRIPT_DIR/../target/release/asusdisplay" ] && [ -x "$SCRIPT_DIR/../target/release/asusdisplay-gui" ]; then
    ROOT="$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)"
    BIN_DIR="$ROOT/target/release"
    ICON_PATH="$ROOT/gui/assets/icon.png"
else
    echo "error: release binaries not found. Run 'cargo build --release --workspace' first." >&2
    exit 1
fi

PREFIX="${PREFIX:-/usr/local}"
SUDO=""
if [ "$(id -u)" -ne 0 ]; then
    SUDO="sudo"
fi

echo "Installing AsusDisplay to $PREFIX..."
$SUDO install -Dm755 "$BIN_DIR/asusdisplay" "$PREFIX/bin/asusdisplay"
$SUDO install -Dm755 "$BIN_DIR/asusdisplay-gui" "$PREFIX/bin/asusdisplay-gui"
$SUDO install -Dm644 "$ROOT/linux/asusdisplay.desktop" /usr/share/applications/asusdisplay.desktop
$SUDO install -Dm644 "$ICON_PATH" /usr/share/icons/hicolor/512x512/apps/asusdisplay.png

echo "Configuring i2c-dev module and udev rules..."
$SUDO install -Dm644 "$ROOT/linux/i2c-dev.conf" /etc/modules-load.d/i2c-dev.conf
$SUDO install -Dm644 "$ROOT/linux/60-asusdisplay-i2c.rules" /etc/udev/rules.d/60-asusdisplay-i2c.rules
$SUDO modprobe i2c-dev 2>/dev/null || true
if command -v udevadm >/dev/null 2>&1; then
    $SUDO udevadm control --reload-rules 2>/dev/null || true
    $SUDO udevadm trigger --subsystem-match=i2c-dev --action=change 2>/dev/null || true
    $SUDO udevadm trigger --subsystem-match=hidraw --action=change 2>/dev/null || true
fi
if command -v update-desktop-database >/dev/null 2>&1; then
    $SUDO update-desktop-database -q /usr/share/applications 2>/dev/null || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    $SUDO gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor 2>/dev/null || true
fi

echo "Done. Launch AsusDisplay from your app menu or run 'asusdisplay-gui'."
