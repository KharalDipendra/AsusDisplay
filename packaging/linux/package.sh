#!/usr/bin/env bash
# Puts the Linux downloads of a release into dist/. Build the programs first.
#   packaging/linux/package.sh v1.2.2 tarball deb appimage
# Installed copies look for their update under these file names, so the names must stay as they are.
set -euo pipefail
cd "$(dirname "$0")/../.."

BUILD="${BUILD:-build/linux}"
TAG="$1"
VERSION="${TAG#v}"
shift
mkdir -p dist

tarball() {
    local name="asusdisplay-$TAG-linux-x86_64"
    local stage="dist/$name"
    install -Dm755 "$BUILD/asusdisplay" "$stage/asusdisplay"
    install -Dm755 "$BUILD/asusdisplay-gui" "$stage/asusdisplay-gui"
    install -Dm755 linux/install.sh "$stage/install.sh"
    install -Dm644 linux/asusdisplay.desktop "$stage/linux/asusdisplay.desktop"
    install -Dm644 linux/60-asusdisplay-i2c.rules "$stage/linux/60-asusdisplay-i2c.rules"
    install -Dm644 linux/i2c-dev.conf "$stage/linux/i2c-dev.conf"
    install -Dm644 assets/icon.png "$stage/icon.png"
    install -Dm644 README.md "$stage/README.md"
    install -Dm644 LICENSE "$stage/LICENSE"
    tar -C dist --owner=0 --group=0 -czf "dist/$name.tar.gz" "$name"
}

# "libc6 (>= 2.34)": the oldest glibc that has every function the programs call.
library_dependencies() {
    local programs work
    programs="$(realpath "$BUILD")"
    work="$(mktemp -d)"
    mkdir "$work/debian"
    printf 'Source: asusdisplay\n\nPackage: asusdisplay\nArchitecture: amd64\n' > "$work/debian/control"
    (cd "$work" && dpkg-shlibdeps -O "$programs/asusdisplay" "$programs/asusdisplay-gui") | sed 's/^shlibs:Depends=//'
}

# Recommended: curl downloads updates, firmware lists and colour reports, and the app draws its text with an installed font.
# Suggested: each is a program that one feature runs when it is there.
deb_control() {
    cat <<EOF
Package: asusdisplay
Version: $VERSION
Section: utils
Priority: optional
Architecture: amd64
Installed-Size: $(du -sk --exclude=DEBIAN dist/deb | cut -f1)
Depends: $1
Recommends: curl, fonts-dejavu-core | fonts-noto-core | fonts-liberation
Suggests: colord, libglib2.0-bin, x11-xserver-utils, xdg-utils, xdotool, xprintidle, zenity | kdialog
Maintainer: Dipendra Kharal <https://github.com/KharalDipendra>
Homepage: https://github.com/KharalDipendra/AsusDisplay
Description: Free ASUS DisplayWidget Center alternative for Linux
 Control ASUS monitors over DDC/CI: brightness, GameVisual modes,
 HDR, OLED care, GamePlus, colour, inputs and profiles.
EOF
}

deb() {
    local libraries
    libraries="$(library_dependencies)"
    rm -rf dist/deb
    make install BUILD="$BUILD" DESTDIR=dist/deb PREFIX=/usr
    install -Dm755 packaging/deb/postinst dist/deb/DEBIAN/postinst
    install -Dm755 packaging/deb/postrm dist/deb/DEBIAN/postrm
    deb_control "$libraries" > dist/deb/DEBIAN/control
    dpkg-deb -Zxz --root-owner-group --build dist/deb "dist/asusdisplay_${VERSION}_amd64.deb"
    dpkg-deb -I "dist/asusdisplay_${VERSION}_amd64.deb"
}

download() {
    curl -fsSL --retry 3 --retry-delay 2 -o "$1" "$2"
}

# The static runtime makes the file start without libfuse2.
appimage() {
    local tools result="dist/AsusDisplay-$VERSION-x86_64.AppImage"
    rm -rf dist/AsusDisplay.AppDir
    make install BUILD="$BUILD" DESTDIR=dist/AsusDisplay.AppDir PREFIX=/usr
    install -m755 linux/AppRun dist/AsusDisplay.AppDir/AppRun
    install -m644 linux/asusdisplay.desktop dist/AsusDisplay.AppDir/asusdisplay.desktop
    install -m644 assets/icon.png dist/AsusDisplay.AppDir/asusdisplay.png
    ln -s asusdisplay.png dist/AsusDisplay.AppDir/.DirIcon

    tools="$(mktemp -d)"
    download "$tools/appimagetool" https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
    download "$tools/runtime" https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64
    chmod +x "$tools/appimagetool"
    ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "$tools/appimagetool" --runtime-file "$tools/runtime" dist/AsusDisplay.AppDir "$result"
    chmod +x "$result"
}

for kind in "$@"; do
    case "$kind" in
        tarball|deb|appimage) "$kind" ;;
        *) echo "error: unknown kind of package: $kind" >&2; exit 1 ;;
    esac
done
