#!/usr/bin/env python3
"""Points the README's download links and the Arch package at a release.

    python3 packaging/set_download_links.py v1.2.2
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PROJECT = "https://github.com/KharalDipendra/AsusDisplay"
START, END = "<!-- DOWNLOAD_LINKS_START -->", "<!-- DOWNLOAD_LINKS_END -->"


def downloads(tag, version):
    return [
        ("Windows (Installer)", f"AsusDisplay-{version}-Setup-x86_64.exe", "Recommended for most Windows users"),
        ("Windows (Portable)", f"asusdisplay-{tag}-windows-x86_64.zip", "GUI + CLI binaries"),
        ("Debian / Ubuntu", f"asusdisplay_{version}_amd64.deb", "Sets up `i2c-dev` + udev automatically"),
        ("Linux (AppImage)", f"AsusDisplay-{version}-x86_64.AppImage", "Portable (glibc 2.35+, no `libfuse2` needed)"),
        ("Linux (Tarball)", f"asusdisplay-{tag}-linux-x86_64.tar.gz", "Extract & run `./install.sh`"),
    ]


def link_table(tag, version):
    rows = [f"| **{platform}** | [`{name}`]({PROJECT}/releases/download/{tag}/{name}) | {notes} |"
            for platform, name, notes in downloads(tag, version)]
    return "\n".join([START, f"Latest release: **[{tag}]({PROJECT}/releases/tag/{tag})**", "",
                      "| Platform | Download | Notes |", "|---|---|---|", *rows, END])


def rewrite(name, change):
    path = ROOT / name
    path.write_text(change(path.read_text(encoding="utf-8")), encoding="utf-8", newline="\n")


def main():
    tag = sys.argv[1]
    version = tag.removeprefix("v")

    def update_readme(text):
        text, count = re.subn(f"{START}.*?{END}", lambda _: link_table(tag, version), text, flags=re.S)
        if count != 1:
            sys.exit("README.md: the DOWNLOAD_LINKS markers are missing")
        text = re.sub(r"asusdisplay_[0-9A-Za-z._-]+_amd64\.deb", f"asusdisplay_{version}_amd64.deb", text)
        return re.sub(r"AsusDisplay-[0-9A-Za-z._-]+-x86_64\.AppImage", f"AsusDisplay-{version}-x86_64.AppImage", text)

    rewrite("README.md", update_readme)
    rewrite("packaging/aur/PKGBUILD", lambda text: re.sub(r"(?m)^pkgver=.*$", f"pkgver={version}", text))


if __name__ == "__main__":
    main()
