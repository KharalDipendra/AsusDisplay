#!/usr/bin/env python3
"""Checks the repository around the code: versions in step, links that lead somewhere, clean files, and what scripts rely on in the tool.

    python3 tests/repo_hygiene.py [PROGRAM...]

PROGRAM is the command-line tool, with whatever is needed to start it in front, such as wine. Without it only the files are checked.
"""
import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
failures = []


def check(ok, message):
    if not ok:
        failures.append(message)


def read(name):
    return (ROOT / name).read_text(encoding="utf-8")


def tracked_files():
    """None outside a git checkout, for example in a release's source archive."""
    if not (ROOT / ".git").exists():
        return None
    out = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z"], check=True, capture_output=True, text=True).stdout
    return [name for name in out.split("\0") if (ROOT / name).is_file()]


# ---------------------------------------------------------------- files

def check_versions():
    header = read("src/version.h")
    match = re.search(r'^#define ASUSDISPLAY_VERSION "([^"]+)"$', header, re.M)
    if not match:
        check(False, "src/version.h has no ASUSDISPLAY_VERSION")
        return
    version = match[1]
    numbers = ",".join((version.split("-")[0].split(".") + ["0"])[:4])
    check(f"#define ASUSDISPLAY_VERSION_COMMAS {numbers.replace(',', ', ')}\n" in header, f"src/version.h: ASUSDISPLAY_VERSION_COMMAS is not {numbers}")
    check(f"\npkgver={version}\n" in read("packaging/aur/PKGBUILD"), f"packaging/aur/PKGBUILD: pkgver is not {version}")
    readme = read("README.md")
    for text in (f"v{version}", f"AsusDisplay-{version}-Setup-x86_64.exe", f"asusdisplay_{version}_amd64.deb"):
        check(text in readme, f"README.md does not mention {text}")


def check_udev_rule():
    rule = read("linux/60-asusdisplay-i2c.rules")
    check('ATTRS{class}=="0x03*"' in rule, "udev rule: must open only the I2C buses of graphics cards (PCI class 0x03)")
    check('ATTRS{idProduct}=="1ac8"' in rule, "udev rule: the light bar (1ac8) is missing")
    check('ATTRS{idProduct}=="1ce0"' in rule, "udev rule: the ProArt dial (1ce0) is missing")


def check_documents():
    documents = [ROOT / "README.md", *sorted((ROOT / "docs").glob("*.md"))]
    everything = "".join(d.read_text(encoding="utf-8") for d in documents)
    for picture in sorted((ROOT / "docs/images").glob("*.png")):
        check(picture.name in everything, f"docs/images/{picture.name} is not used in README.md or docs/")
    for document in documents:
        text = document.read_text(encoding="utf-8")
        for target in re.findall(r'\]\(([^)\s]+)\)|(?:src|href)="([^"]+)"', text):
            path = re.split(r"[?#]", target[0] or target[1])[0]
            if path and "://" not in path:
                check((document.parent / path).exists(), f"{document.name} links to {path}, which does not exist")
        for path in re.findall(r"`((?:src|tests|docs|linux|packaging|assets)/[\w./-]+)`", text):
            check((ROOT / path).exists(), f"{document.name} mentions {path}, which does not exist")


def check_tracked(files):
    unwanted = re.compile(r"(^|/)CLAUDE\.md$|^(re|build|dist|target)/|\.(o|a|d|exe|res|deb|AppImage|zip|gz)$")
    for name in files:
        check(not unwanted.search(name), f"{name} must not be tracked")
        data = (ROOT / name).read_bytes()
        check(b"\0" in data or b"\r" not in data, f"{name} has Windows line endings")


# ---------------------------------------------------------------- the command-line tool

COMMANDS = ("list", "status", "features", "get", "set", "profile", "report", "firmware", "color-report", "icc", "dial", "zenscreen", "os",
            "update", "lightbar")
OPTIONS = ("--display", "--all", "--force", "--bus", "--sleep-mult", "--no-cache", "--json", "--verbose")

REPLY_ITEM = {"model": "XG27ACDMS", "id": r"\\.\DISPLAY1", "text": "75 / 100", "key": "brightness", "label": "Brightness",
              "group": "Picture", "code": "0x10", "current": 75, "max": 100, "unavailable": False}


def run(program, *args, env=None):
    return subprocess.run([*program, *args], capture_output=True, text=True, encoding="utf-8", timeout=30, env=env)


def check_help(program):
    result = run(program, "--help")
    check(result.returncode == 0, "--help failed")
    for word in COMMANDS + OPTIONS:
        check(word in result.stdout, f"--help does not mention {word}")
    export = run(program, "profile", "export", "--help")
    check(export.returncode == 0 and "--dwc" in export.stdout, "profile export --help does not mention --dwc")
    for args in (["list"], ["status"], ["get"], ["set"], ["profile", "import"]):
        check(run(program, *args, "--help").returncode == 0, f"{' '.join(args)} --help failed")


def answer_once(server, requests):
    try:
        connection, _ = server.accept()
    except TimeoutError:
        return
    with connection, connection.makefile("rw", encoding="utf-8", newline="\n") as stream:
        connection.settimeout(5)
        requests.append(stream.readline())
        stream.write(json.dumps({"ok": True, "items": [REPLY_ITEM]}) + "\n")


def check_status_bar_output(program):
    """The Waybar example in docs/ADVANCED.md reads `--json get brightness` while the app runs. Here we play the app."""
    token = "hygienetesttoken0123456789abcdef"
    requests = []
    with tempfile.TemporaryDirectory() as config, socket.create_server(("127.0.0.1", 0)) as server:
        server.settimeout(10)
        folder = Path(config) / "asusdisplay"
        folder.mkdir()
        (folder / "daemon.addr").write_text(f"127.0.0.1:{server.getsockname()[1]} {token}\n", encoding="utf-8", newline="\n")
        app = threading.Thread(target=answer_once, args=(server, requests), daemon=True)
        app.start()
        result = run(program, "--json", "get", "brightness", env={**os.environ, "XDG_CONFIG_HOME": config, "APPDATA": config})
        app.join(10)
    check(requests and requests[0].startswith(f"AUTH {token} CLI "), f"the tool did not sign in to the running app: {requests}")
    check(result.returncode == 0, f"--json get brightness failed: {result.stderr}")
    try:
        value = json.loads(result.stdout)
    except ValueError:
        check(False, f"--json get brightness printed no JSON: {result.stdout!r}")
        return
    for key in ("model", "key", "current", "max", "text", "unavailable"):
        check(value.get(key) == REPLY_ITEM[key], f"--json get brightness: {key} is {value.get(key)!r}")


def main():
    check_versions()
    check_udev_rule()
    check_documents()
    files = tracked_files()
    if files is not None:
        check_tracked(files)
    program = sys.argv[1:]
    if program:
        check_help(program)
        if len(program) == 1:  # Wine puts its own APPDATA in place of ours, so there the tool would not find us
            check_status_bar_output(program)
    for failure in failures:
        print(f"FAIL {failure}")
    print(f"repo_hygiene: {len(failures)} problems" if failures else "repo_hygiene: ok")
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
