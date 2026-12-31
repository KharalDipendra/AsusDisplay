#!/usr/bin/env python3
"""Runs the same command lines through two builds of the command-line tool and reports every difference.

    python3 tests/compare_cli.py OLD NEW FAKE_LIBRARY [--only TEXT] [--jobs N] [--limit N]

OLD and NEW are the two programs, FAKE_LIBRARY is tests/fake/i2c.c as a shared library (see tests/fake/README.md).

Both programs run in the same folder, one after the other, each time with fresh copies of the simulated devices, an empty config folder and
stand-ins for curl, xrandr, gsettings and the like. Compared are the text on stdout and stderr, the exit code, every value written to a
device, every call of a stand-in, every request to a running app, and every file left behind with its content and permissions. Only the order in
which the settings of a monitor are listed may differ.
"""
import argparse
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
from concurrent.futures import ProcessPoolExecutor
from functools import partial
from pathlib import Path

HERE = Path(__file__).resolve().parent
MONITORS = HERE / "fake" / "monitors"
ALL = sorted(p.stem for p in MONITORS.glob("*.mon"))
VERSION_IN_WEB = "99.0.0"


class Case:
    """Command lines that run one after the other on the same desk."""

    def __init__(self, steps, desk=("pg27aqdm",), faults=(), config=None, files=None, tools=None, web=None, app=None, env=None, extra=()):
        self.steps = [s.split() if isinstance(s, str) else list(s) for s in steps]
        self.desk = desk          # names of monitor files
        self.faults = faults      # lines added to every monitor, light bar and dial
        self.config = config or {}  # files in the config folder
        self.files = files or {}  # files in the current folder
        self.tools = tools or {}  # program name -> (exit code, output)
        self.web = web or {}      # last part of an address -> content, or a number for that HTTP status
        self.app = app            # command -> answer of a running app
        self.env = env or {}
        self.extra = extra        # lightbar.bar, dial.dial, power


# ---------------------------------------------------------------- stand-ins

TOOL = """#!/bin/sh
echo "{name}: $*" >> "$LOGS/tools.log"
/bin/cat "$LOGS/{name}.out"
exit {code}
"""

# Answers from $WEB, by the last part of the address. $WEB/NAME.status holds a status other than 200. With -I there may be several addresses,
# after "--", and each gets the line that -w asks for.
CURL = r"""#!/bin/sh
format= head= fail= read_body= addresses= previous=
for word in "$@"; do
    case $previous in -w) format=$word ;; esac
    case $word in -I) head=1 ;; -f) fail=1 ;; @-) read_body=1 ;; esac
    [ "$previous" = -- ] || [ -n "$addresses" ] && addresses="$addresses $word"
    previous=$word
done
body=
[ -n "$read_body" ] && body=$(/bin/cat)
for address in ${addresses:-$previous}; do
    echo "curl: ${head:+HEAD }$address $body" >> "$LOGS/tools.log"
    file=$WEB/${address##*/} status=404
    [ -f "$file" ] && status=200
    [ -f "$file.status" ] && read -r status < "$file.status"
    if [ -n "$fail" ] && [ "$status" -ge 400 ]; then
        echo "curl: (22) The requested URL returned error: $status" >&2
        exit 22
    fi
    [ -z "$head" ] && [ -f "$file" ] && /bin/cat "$file"
    case $format in *}"
") printf '%s\n' "$status" ;; ?*) printf '%s%s' "${format%%%*}" "$status" ;; esac
done
exit 0
"""


def write_script(path, text):
    path.write_text(text)
    path.chmod(0o755)


class App:
    """A running app: answers what the case tells it to and remembers the requests."""

    def __init__(self, answers):
        self.answers = answers
        self.requests = []
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            try:
                connection, _ = self.listener.accept()
            except OSError:
                return
            with connection:
                line = connection.makefile("rb").readline().decode("utf-8", "replace")
                self.requests.append(line)
                request = json.loads(line[line.index("{"):])
                answer = self.answers.get(request["cmd"])
                if answer is not None:
                    text = answer if isinstance(answer, str) else json.dumps(answer)
                    connection.sendall(text.encode() + b"\n")

    def close(self):
        self.listener.shutdown(socket.SHUT_RDWR)
        self.listener.close()


# ---------------------------------------------------------------- running

def prepare(root, case, program, app):
    for name in ("desk", "config/asusdisplay", "home", "work", "bin", "logs", "web", "program"):
        (root / name).mkdir(parents=True)
    for name in [m + ".mon" for m in case.desk] + list(case.extra):
        text = (MONITORS / name).read_text()
        (root / "desk" / name).write_text(text + "".join(f"\nfault {f}" for f in case.faults) + "\n")
    for folder, files in (("config/asusdisplay", case.config), ("work", case.files)):
        for name, content in files.items():
            path = root / folder / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content if isinstance(content, bytes) else content.encode())
    for name, (code, output) in case.tools.items():
        write_script(root / "bin" / name, TOOL.format(name=name, code=code))
        (root / "logs" / f"{name}.out").write_text(output)
    if case.web is not None:
        write_script(root / "bin" / "curl", CURL)
        for name, content in case.web.items():
            path = root / "web" / name
            if isinstance(content, int):
                path.with_name(name + ".status").write_text(f"{content}\n")
            else:
                path.write_bytes(content if isinstance(content, bytes) else content.encode())
    if app:
        (root / "config/asusdisplay/daemon.addr").write_text(f"127.0.0.1:{app.port} 00112233445566778899aabbccddeeff\n")
    # An update may replace the program, so it is a copy.
    shutil.copy2(program, root / "program" / "asusdisplay")


def tool_calls(log, case):
    """The programs ask for several firmware files at once and stop when one is there, so the order and number of those calls vary.
    Reading the theme once more or less makes no difference to anybody."""
    calls = [c for c in log.splitlines(keepends=True) if not c.startswith(b"gsettings: get")]
    others = [c for c in calls if not c.startswith(b"curl: HEAD")]
    probes = sorted(c for c in calls if c.startswith(b"curl: HEAD"))
    return b"".join(others + (probes if not case.web else []))


def snapshot(root, case):
    found = {}
    for folder, _, names in os.walk(root):
        relative = os.path.relpath(folder, root)
        if relative.split(os.sep)[0] in ("bin", "web") or ".sys" in relative.split(os.sep):
            continue
        for name in names:
            path = Path(folder, name)
            key = os.path.join(relative, name)
            if key in ("program/asusdisplay",) or name.endswith(".out"):
                continue
            content = path.read_bytes()
            found[key] = (oct(path.stat().st_mode & 0o777), tool_calls(content, case) if name == "tools.log" else content)
        if not names:
            found[relative + os.sep] = ("folder", b"")
    return found


def run_case(root, case, program, library, app):
    prepare(root, case, program, app)
    env = {
        "PATH": str(root / "bin"), "HOME": str(root / "home"), "XDG_CONFIG_HOME": str(root / "config"), "LANG": "C.UTF-8",
        "FAKE_MONITORS": str(root / "desk"), "FAKE_NO_WAIT": "1", "LD_PRELOAD": library,
        "LOGS": str(root / "logs"), "WEB": str(root / "web"), "ASAN_OPTIONS": "verify_asan_link_order=0", **case.env,
    }
    results = []
    for step in case.steps:
        command = [str(root / "program" / "asusdisplay"), *step]
        try:
            done = subprocess.run(command, cwd=root / "work", env=env, stdin=subprocess.DEVNULL, capture_output=True, timeout=60)
            results.append((done.returncode, done.stdout, done.stderr))
        except subprocess.TimeoutExpired:
            results.append(("timeout", b"", b""))
    left = snapshot(root, case)
    requests = []
    if app:
        requests, app.requests = app.requests, []
    shutil.rmtree(root)
    return results, left, requests


def show(value):
    text = value.decode("utf-8", "replace") if isinstance(value, bytes) else str(value)
    return text if len(text) < 2500 else text[:2500] + f"... ({len(text)} characters)"


LISTS_SETTINGS = ("status", "features", "debug", "report")


def sorted_settings(value):
    """JSON in which settings are in the order of their keys."""
    if isinstance(value, dict):
        return {k: sorted_settings(v) for k, v in value.items()}
    if isinstance(value, list):
        items = [sorted_settings(v) for v in value]
        by_key = all(isinstance(v, dict) and "key" in v for v in items)
        return sorted(items, key=lambda v: v["key"]) if by_key else items
    return sorted_lines(value) if isinstance(value, str) else value


def sorted_lines(text):
    """The lines between two empty lines in alphabetical order. A line far to the right belongs to the one above it."""
    blocks = text.replace("\n" + " " * 37, "\0").split("\n\n")
    return "\n\n".join("\n".join(sorted(block.split("\n"))) for block in blocks)


def same_but_for_order(step, old, new):
    """Old and new have the settings of a monitor in a different order, which is the only thing allowed to differ."""
    if not any(word in LISTS_SETTINGS for word in step):
        return False
    old, new = old.decode("utf-8", "replace"), new.decode("utf-8", "replace")
    try:
        return sorted_settings(json.loads(old)) == sorted_settings(json.loads(new))
    except ValueError:
        return sorted_lines(old) == sorted_lines(new)


def first_difference(old, new):
    """The lines around the first difference of two texts."""
    a, b = show_lines(old), show_lines(new)
    at = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
    return "\n".join([f"      line {at + 1}", *("      - " + x for x in a[at:at + 4]), *("      + " + y for y in b[at:at + 4])])


def show_lines(value):
    return value.decode("utf-8", "replace").split("\n") if isinstance(value, bytes) else str(value).split("\n")


def compare(folder, args, numbered_case):
    number, case = numbered_case
    root = Path(folder) / str(number)
    app = App(case.app) if case.app is not None else None
    try:
        old = run_case(root, case, args.old, args.library, app)
        new = run_case(root, case, args.new, args.library, app)
    finally:
        if app:
            app.close()
    problems = []
    desk = ",".join(case.desk) + "".join(f" [{f}]" for f in case.faults)
    for step, a, b in zip(case.steps, old[0], new[0]):
        for what, x, y in zip(("exit code", "stdout", "stderr"), a, b):
            if x != y and not (what == "stdout" and same_but_for_order(step, x, y)):
                problems.append(f"  asusdisplay {' '.join(step)}\n    on {desk}: {what}\n{first_difference(x, y)}")
    for name in sorted(old[1].keys() | new[1].keys()):
        a, b = old[1].get(name, ("missing", b"")), new[1].get(name, ("missing", b""))
        if a != b:
            detail = first_difference(a[1], b[1]) if a[1] != b[1] else f"      - {a[0]}\n      + {b[0]}"
            problems.append(f"  after {' ; '.join(' '.join(s) for s in case.steps)[:300]}\n    on {desk}: file {name}\n{detail}")
    if old[2] != new[2]:
        problems.append(f"  requests to the app for {case.steps}\n      - {old[2]}\n      + {new[2]}")
    return problems


# ---------------------------------------------------------------- the command lines

TREE = {
    "": ["list", "status", "features", "get", "set", "debug", "caps", "raw", "lightbar", "profile", "report", "firmware", "color-report", "icc",
         "dial", "zenscreen", "os", "update"],
    "lightbar": ["status", "white", "front", "front-off", "rgb", "rgb-off", "preset", "off"],
    "profile": ["list", "save", "apply", "delete", "export", "import"],
    "firmware": ["check"],
    "icc": ["list", "install"],
    "dial": ["status", "mode", "vibration"],
    "os": ["info", "hdr", "rotate", "theme", "taskbar-autohide"],
}


def usage_lines():
    """Help, and every way to get a command line wrong."""
    paths = [f"{parent} {child}".split() for parent, children in TREE.items() for child in children]
    parents = [p.split() for p in TREE]
    for path in [[], *paths]:
        for rest in ("--help", "-h", "--version", "-V", "--bogus", "-x", "--jsno", "--dispaly 1", "--json=1", "-a --json=1", "--verbos -a", "x y z q w",
                     "-a -a", "-b", "-b x", "--bus= ", "--sleep-mult", "-d", "-- --json x y z q", "help", "-hx", "-ax", "--help=1", "a -a --no-cache=2",
                     "--dcw", "--downlaod x", "--ot x", "--chek"):
            # Not --json, or commands that need no more arguments would just run.
            yield [*path, *rest.split()]
        yield ["help", *path]
        yield ["help", *path, "nothing"]
        yield ["help", *path, "help"]
    for path in parents:
        for word in ("", "lst", "stat", "statu", "sav", "whte", "frnt", "front", "chek", "instal", "modes", "hrd", "rgb-of", "LIST", "-", "é", "liste"):
            yield [*path, word]
            yield [*path, "--", word]
        yield path
        yield [*path, "-a"]
        yield [*path, "-v", "--no-cache", "-d", "x", "-f"]
        yield [*path, "help", "help"]
        yield [*path, "help", "help", "x"]
        yield [*path, "help", "-x"]
    yield from (line.split() for line in """
        --bogus list|--chek update|--dwc profile export a b|--ou color-report|--dw export|profile --dw export a b|firmware --downlod check
        -b -1 list|-b 99999999999 list|-b 99999999999999999999 list|-b -99999999999999999999 list|--bus=-1 list|--bus=-99999999999999999999 list
        -b x --bogus list|-b x --json list|-b x -h|-b x list --help|-b x get|-b x help|-b -- list|-b --json|-b=x list|-b 1 -b 2 --bogus|-bx list
        --sleep-mult x list|--sleep-mult 0x10 list|--sleep-mult -1 list|--sleep-mult 1..2 list|--sleep-mult 1e list|--sleep-mult infinit list
        --sleep-mult= list|--sleep-mult 1 --sleep-mult 1 list|-d 1 -d 2 list|-aa list|--json --json list|-ax5 list|-hV|-Vh|-V -h|--Json list|--JSON list
        ---json list|--=5 list|-= list|-a= list|-djson -x|--version=2|--help bogus|bogus --help|get --help x y z
        get -5|get -V|get -a|get x y|get -- x y|get --bogus x|get x --bogus|get x -a --bogus|get --all --jsn
        set|set x|set x --json|set x --display=2|set x -d 2|set -5 3|set x -5 -6|set x -5 --json=5 y|set x -- -5 -6|set x 1 2|set x 1 --bogus|set x 1 -h
        set --bogus x|set x -d|set -d 1 x -d|set x 1 -5
        raw|raw -5|raw 1 -5|raw 1 2 3|raw 1 2 --jsn|raw 1 --jsn|raw --jsn|raw 1 2 -a --jsn|raw 1 2 --json=1|raw 1 --json=1|raw -a
        lightbar white|lightbar white 50|lightbar white 300 1|lightbar white 50 99999|lightbar white -5 3000|lightbar white 1 -5|lightbar white x y
        lightbar white 300 --bogus|lightbar white 300|lightbar white 300 x y|lightbar white +5 -a|lightbar white 1 2 3|lightbar front 1 2 3|lightbar white 1.5 3
        lightbar rgb|lightbar rgb static 1 2|lightbar rgb static 1 2 x|lightbar rgb static 256 0 0|lightbar rgb static 1 2 3 4|lightbar -a white|lightbar -a --json=1
        profile save|profile save a b|profile export a|profile export a b c|profile export a b --dw|profile export a b --dwc=1|profile export a --dwc=1
        profile export --dwc=1|profile export a b --dwc --dwc|profile export --dwc a b --json=1|profile export a b --json=1
        firmware check --download|firmware check --download=|firmware check --download x --download y|firmware check --download x --json=1|firmware check x
        color-report --out|color-report --out=|color-report --out x y|color-report --out x --json=1|color-report x
        os rotate x|os rotate 70000|os rotate|os rotate -90|os theme|os theme both|os theme light -- dark x|os hdr|os hdr on off|os taskbar-autohide
        update --chek|update x|update --check=1|update --check --check|update --check --json=1|icc install|icc install a b|dial mode|dial mode a b
        list list|profile list list|profile profile|list -d 1 -d|list -d 1 -d 2 -d 3|--verbose=|list --all=|list -V|list --version|list - |list -- x|-
    """.replace("\n", "|").split("|") if line.strip())
    yield ["icc", "install", ""]
    yield ["profile", "import", ""]
    yield ["profile", "export", "a", ""]
    yield ["color-report", "--out", ""]
    yield ["-b", "", "list"]
    yield ["lightbar", "white", "", "1"]
    yield ["-d", "two words", "--", "two words"]
    yield [b"a\xffb"]
    yield ["get", b"a\xffb"]
    yield ["list", b"--a\xffb"]
    yield ["list", b"-\xff"]
    yield ["-d", b"a\xffb", "list"]
    yield ["set", "x", b"\xff"]


READS = ["list", "status", "status --all", "features", "features --all", "debug", "caps", "report", "zenscreen", "raw 0x10", "raw 0xDC", "raw 0x01",
         "raw 255", "raw 256", "raw -- -1", "raw x", "raw 0x", "raw 0x100"]

VALUES = ["0", "1", "50", "100", "65535", "65536", "0x32", "+5", "-5", "+0", "+x", "--5", "50%", "on", "off", "toggle", "ON", "next", "", " 7 ", "nonsense"]


def feature_table(args, monitor):
    """Names and choices of every setting `monitor` could have, as the old program lists them."""
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder) / "run"
        results, _, _ = run_case(root, Case(["features --all --json"], [monitor]), args.old, args.library, None)
    return json.loads(results[0][1])["features"]


def setting_cases(args):
    for monitor in ALL:
        features = feature_table(args, monitor)
        keys = [f["key"] for f in features]
        yield Case([["get", key] for key in keys] + [["get", key.upper(), "--json"] for key in keys[::7]], [monitor])
        for f in features:
            values = VALUES if f["kind"] == "continuous" else VALUES[:3] + ["toggle", "on", "nonsense", "+1", ""]
            values = values + [c["name"] for c in f["choices"]] + [c["label"] for c in f["choices"][:2]]
            yield Case([["set", f["key"], v, *(["--force"] if i % 2 else [])] for i, v in enumerate(values)] + ["status --json"], [monitor])
        yield Case([["set", f["key"], c["name"], "--force", "--json"] for f in features for c in f["choices"][-1:]], [monitor])


def monitor_cases():
    for monitor in ALL:
        yield Case(READS + [line + " --json" for line in READS], [monitor])
        yield Case(["raw 0x10 33", "raw 0x10 33 --json", "raw 0x10", "raw 0x03 1", "raw 0x10 65536", "raw 0x10 -- -1", "raw 0x10 x", "raw 0xE2 0xFFFF"], [monitor])
        yield Case(["get nothing", "set nothing 1", "get nothing --json", "set Brightness 41", "get BRIGHTNESS", "-v list", "-v status", "status --no-cache",
                    "--sleep-mult 2 get brightness", "--sleep-mult nan get brightness", "--sleep-mult inf list", "--sleep-mult -- list"], [monitor])
    yield Case(READS + ["-d all " + line for line in READS] + ["-d all --json " + line for line in READS], ALL)
    selectors = ["0", "3", "9", "10", "99", "-1", "all", "ALL", "pg27", "PG27AQDM", "XG27", "27", "asus", "rog xg27uq", "DP-1", "dp-3", "HDMI-A-1", "HDMI",
                 "/dev/i2c-5", "i2c-5", "R5LMQS081234", "r5lmqs081234", "R5LM", "", " ", " 1 ", "unknown", "dell", "none", "+1", "0x1", "1,2", "é"]
    for command in (["get", "brightness"], ["get", "brightness", "--json"], ["set", "brightness", "12"], ["zenscreen"]):
        yield Case([["-d" + s if s else "--display=", *command] for s in selectors], ALL)
        yield Case([["-d", s, *command] for s in selectors if s[:1] != "-"], ALL)
    yield Case([f"-b {n} {c}" for n in (5, 6, 7, 12, 14, 15, 99, 4294967295) for c in ("list", "list --json", "get brightness", "-v list", "status")], ALL)
    yield Case(["-b +5 list", "-b=5 list", "-ab5 list", "--bus=5 list", "-b 5 list -b 6", "-d 1 list -d 2", "-d 1 get brightness -d 2", "--json list --json",
                "-a features", "-d 1 list -- ", "list --", "-djson list", "--sleep-mult 0.5 -b 5 list -b 7 --sleep-mult 3"], ALL)
    yield Case(["list", "list --json", "status", "status --json", "-v list", "-b 5 list", "get brightness", "profile save x", "raw 1", "raw x", "-d 7 os hdr on"], [])
    yield Case(["get brightness", "status", "caps", "status"], ["xg27uq"], config={"caps_cache.json": "{ damaged"})
    yield Case(["status", "caps", "status --no-cache", "caps --no-cache", "raw 0xFF 7", "caps", "status"], ["xg27acs", "pa32ucxr"])


def fault_cases():
    commands = ["list", "status", "status --json", "caps", "caps --json", "features", "debug", "get brightness", "set brightness 40", "raw 0x10", "raw 0x10 5", "report",
                "zenscreen", "profile save x", "profile apply x", "-v list", "-d all get brightness", "-d all --json get brightness"]
    for fault in ("no-reply", "off", "bad-checksum 2", "bad-checksum 3", "bad-checksum 1", "empty-reply 2", "empty-reply 1", "empty-reply 5", "slow 5",
                  "unsupported 10", "unsupported DC", "unsupported EF", "unsupported FD", "unsupported FF", "denied", "missing", "busy"):
        for desk in (["pg27aqdm"], ["xg27uq"], ["unnamed", "pa32ucxr"]):
            yield Case(commands, desk, faults=[fault])


def profile_cases():
    lines = ["profile list", "profile list --json", "profile save Work", "profile save Work --json", "profile list", "profile list --json", "set brightness 3",
             "profile apply Work", "profile apply work", "profile apply Work --json", "get brightness", "profile export Work out.json", "profile export Work dwc.json --dwc",
             "profile export Work sub/dir/x.json --json", "profile export Work /nowhere/x.json", "profile export Missing x.json", "profile import out.json",
             "profile import dwc.json", "profile import dwc.json --json", "profile import missing.json", "profile import .", "profile delete Work", "profile delete Work",
             "profile delete Work --json", "profile list", "profile apply Work", "profile delete dwc --json"]
    for monitor in ALL:
        yield Case(lines, [monitor])
    names = ["Résumé", "a/b", "..", ".", "", " ", " x ", "CON", "a:b*c?", "a\nb", "x" * 60, "x" * 300, "日本", "a.json", "-dash", "\"quoted\""]
    yield Case([["profile", verb, "--", *([name] if verb != "export" else [name, "o.json"])] for name in names for verb in ("save", "list", "apply", "export", "delete")
                if verb != "list"] + ["profile list"])
    yield Case([["profile", "save", "--", n] for n in names] + ["profile list", "profile list --json"])
    good = '{"name":"Hand","model":"PG27AQDM","vcp_values":{"0x10":12,"0x12":"34","0xE2":1}}'
    files = {
        "good.json": good, "numbers.json": '{"name":"N","model":"M","vcp_values":{"0x10":12,"18":70000,"0x14":-1}}', "empty.json": "", "list.json": "[]",
        "broken.json": '{"name":', "flat.json": '{"0x10": 5, "18": "0x20", "x": 3, "Brightness": 7}', "noname.json": '{"model":"M","vcp_values":{}}',
        "plain.json": '{"name":"Plain","model":"PG27AQDM","vcp_values":{"0x10":21,"0x12":22,"0xD6":4,"0x04":1,"0x60":15}}',
        "dwc.json": '{"ModelName":"PG27AQDM","ProductLine":"Gaming","DisplayMode":"Racing","vcp":{"10":"33","12":"0x20","zz":"1"}}',
        "bytes.json": b'{"name":"\xff"}', "extra.json": good[:-1] + ',"asus_compat":{"a":1,"b":-5},"more":[1,2]}', "bom.json": b"\xef\xbb\xbf" + good.encode(),
    }
    steps = [step for name in files for step in (f"profile import {name}", f"profile import {name} --json")]
    yield Case(steps + ["profile list", "profile list --json", "profile apply Plain", "profile apply Hand", "-d all profile apply Plain", "status"], ["pg27aqdm", "pa32ucxr"], files=files)
    yield Case(["profile list", "profile apply good", "profile apply Hand", "profile apply broken", "profile delete broken", "profile list --json"],
               config={"profiles/" + name: content for name, content in files.items()})


def device_cases():
    bars = ["lightbar status", "lightbar status --json", "lightbar white 100 6500", "lightbar white 0 2700", "lightbar white 50 4000", "lightbar status", "lightbar front 101 9000",
            "lightbar white 200 100 --json", "lightbar status --json", "lightbar front-off", "lightbar front-off --json", "lightbar status", "lightbar rgb-off", "lightbar rgb-off --json",
            "lightbar status", "lightbar off", "lightbar off --json", "lightbar status", "lightbar preset Reading", "lightbar status", "lightbar preset gaming --json",
            "lightbar preset NIGHT", "lightbar preset nothing", "lightbar rgb pink 1 2 3", "lightbar rgb pink 1 2 3 --json", "-v lightbar status", "-d 9 lightbar status"]
    bars += [f"lightbar rgb {e} 255 0 7" for e in ("static", "Breath", "breathing", "STROBE", "cycle", "color-cycle", "rainbow", "1", "off")] + ["lightbar rgb static 1 2 3 --json"]
    dials = ["dial status", "dial status --json", *[f"dial mode {m}" for m in ("ms", "microsoft", "asus", "OSD", "calicontrol", "calibration", "nothing", "1", "")],
             "dial status", "dial mode asus --json", "dial vibration off", "dial status", "dial vibration on --json", "dial vibration enable", "dial vibration DISABLED",
             "dial vibration maybe", "dial status --json"]
    presets = '[{"name":"Mine","front_on":true,"brightness":10,"kelvin":3000,"rgb_on":true,"effect":"Cycle","r":1,"g":2,"b":3}]'
    for extra in ((), ("lightbar.bar",), ("dial.dial",), ("lightbar.bar", "dial.dial", "power")):
        yield Case(bars + dials + ["zenscreen", "zenscreen --json"], ["mb16ahp"], extra=extra)
    for fault, lines in (("no-reply", bars[1:4] + bars[-1:] + dials), ("denied", bars + dials)):  # a silent light bar takes three seconds
        yield Case(lines, [], faults=[fault], extra=("lightbar.bar", "dial.dial"))
    yield Case([["lightbar", "preset", " mine "], "lightbar preset Mine --json", "lightbar preset Reading"], [], extra=("lightbar.bar",),
               config={"lightbar_presets.json": presets, "lightbar_presets_LB0001.json": presets})


def system_cases():
    displays = "Screen 0: minimum 320 x 200, current 4480 x 1440\nDP-1 connected primary 2560x1440+0+0 (normal left) 597mm x 336mm\n   2560x1440 240.00*+\n" \
               "DP-2 disconnected (normal)\nHDMI-A-1 connected 1920x1080+2560+-20 left (normal) 1mm x 1mm\nDP-9 connected (normal)\n"
    hypr = '[{"id":0,"name":"DP-1","width":2560,"height":1440,"refreshRate":239.96,"x":0,"y":-5,"transform":1,"focused":true},{"name":"DP-2","width":1920,"height":1080},{"name":3}]'
    lines = ["os info", "os info --json"]
    themes = [f"os theme {t} {m}" for t in ("system", "app", "APPS", "both", "all") for m in ("light", "Dark", "blue")] + ["os theme both light --json"]
    monitor = ["os hdr on", "os hdr off --json", "os hdr maybe", "-d 1 os hdr enable", *[f"os rotate {d}" for d in (0, 90, 180, 270, 45, 360)], "os rotate 90 --json",
               "-d all os rotate 180", "-d all --json os hdr off", "os taskbar-autohide on", "os taskbar-autohide maybe", "os taskbar-autohide off --json"]
    desk = ["pg27aqdm", "xg27acs", "unnamed"]
    every = lines + themes + monitor + ["-d 2 os rotate 90"]
    yield Case(every, desk)
    yield Case(every, desk, tools={"xrandr": (0, displays), "gsettings": (0, "'prefer-dark'\n"), "kscreen-doctor": (0, "")})
    yield Case(every, desk, tools={"hyprctl": (0, hypr), "gsettings": (0, "'default'\n"), "xrandr": (1, "")})
    yield Case(every, desk, tools={"hyprctl": (0, "no json"), "xrandr": (0, displays), "gsettings": (1, ""), "plasma-apply-colorscheme": (0, ""), "kscreen-doctor": (1, "")})
    yield Case(["icc list", "icc list --json", "icc install a.icc", "icc install a.icc --json", "icc install B.ICM", "icc install notes.txt", "icc install missing.icc", "icc install .",
                "icc install sub/c.icc", "icc list", "icc list --json"], [], files={"a.icc": "one", "B.ICM": "two", "notes.txt": "n", "sub/c.icc": "three"}, tools={"colormgr": (0, "")})
    yield Case(["icc list", "icc install a.icc"], [], files={"a.icc": "one"}, env={"HOME": ""})


def release(version=VERSION_IN_WEB, **more):
    base = "https://github.com/KharalDipendra/AsusDisplay/releases/download/v" + version + "/"
    names = [f"asusdisplay-v{version}-linux-x86_64.tar.gz", f"AsusDisplay-{version}-x86_64.AppImage", f"asusdisplay_{version}_amd64.deb", "SHA256SUMS.txt"]
    return json.dumps({"tag_name": "v" + version, "html_url": "https://github.com/KharalDipendra/AsusDisplay/releases/tag/v" + version, "body": "Notes\nmore",
                       "assets": [{"name": n, "browser_download_url": base + n, "size": 3500000} for n in names], **more})


def network_cases():
    updates = ["update --check", "update --check --json", "update", "update --json"]
    for latest in (release(), release("1.2.2"), release("0.1.0"), release(html_url="https://evil.example/"), "{}", "nonsense", 403, 500, None,
                   release(prerelease=True), release(assets=[])):
        yield Case(updates, [], web={} if latest is None else {"latest": latest})
    yield Case(updates, [], web={"latest": release(), "SHA256SUMS.txt": "0" * 64 + f"  asusdisplay-v{VERSION_IN_WEB}-linux-x86_64.tar.gz\n",
                                 f"asusdisplay-v{VERSION_IN_WEB}-linux-x86_64.tar.gz": "not the right bytes"})
    yield Case(updates, [], tools={"dpkg-query": (0, "install ok installed")}, web={"latest": release()})
    yield Case(updates, [], tools={"pacman": (0, "asusdisplay")}, web={"latest": release()})

    checks = ["firmware check", "firmware check --json", "firmware check --download got", "firmware check --download got --json", "-d all firmware check"]
    for monitor in ALL:
        yield Case(checks, [monitor])
    report = json.dumps([{"model": "PA32UCXR", "ssn_color_calibration": "NALMTF045678", "start_time": "2024-01-02", "color_meter_model": "CA-410", "srgb_cct": "6480,6500.4,6510",
                          "srgb_delta_e": "0.5,0.75,x,1.25,-1", "srgb_calibrated_gamma": "2.21", "sdr_gamma": 2.2, "srgb_color_11_x": 41.2, "srgb_color_11_y": 21.3,
                          "srgb_color_11_z": 1.9, "srgb_color_15_x": 35.8, "srgb_color_15_y": 71.5, "srgb_color_15_z": 11.9, "srgb_color_19_x": 18.0, "srgb_color_19_y": 7.2,
                          "srgb_color_19_z": 95.0}])
    lines = ["color-report", "color-report --json", "color-report --out r.html", "color-report --out r2.html --json", "color-report --out /nowhere/r.html", "-d 1 color-report",
             "-d 2 color-report"]
    for answer in (report, report[1:-1], "[]", "{}", "", "<html>", "[{]", '[{"srgb_delta_e": null, "model": 3}]', 401, 404):
        yield Case(lines, ["pa32ucxr", "unnamed", "u2723qe"], web={"factory_color_report": answer}, env={"ASUS_PROART_REPORT_KEY": " secret "})
    yield Case(lines, ["pa32ucxr"], web={"factory_color_report": report}, config={"proart_report_key.txt": "from-file\n"})
    yield Case(lines, ["pa32ucxr"], web={"factory_color_report": report})


def firmware_found_cases(args):
    """Lets the old program say which addresses it tries, then puts a file at each of the first ones."""
    for monitor in ALL:
        with tempfile.TemporaryDirectory() as folder:
            _, left, _ = run_case(Path(folder) / "run", Case(["firmware check"], [monitor]), args.old, args.library, None)
        tried = [line.split()[-1].split("/")[-1] for line in left.get("logs/tools.log", ("", b""))[1].decode().splitlines()]
        for name in sorted({tried[0], tried[len(tried) // 2], tried[-1]} if tried else ()):
            yield Case(["firmware check", "firmware check --json", "firmware check --download got", "firmware check --download got/deep --json", "firmware check --download /proc/x"],
                       [monitor], web={name: "firmware bytes"})


def app_cases():
    """What OLD prints with a running app is less than without one, and it goes to the monitors itself when the app says nothing. NEW prints the
    same either way and reports an error. So here are only the cases in which both agree; tests/connection.c and tests/remote.c have the rest."""
    item = {"model": "PG27AQDM", "id": "/dev/i2c-5", "text": "55", "key": "brightness", "label": "Brightness", "group": "Picture", "code": "0x10", "current": 55, "max": 100,
            "unavailable": False, "on": None, "selected": None}
    monitor = {"index": 0, "model": "PG27AQDM", "id": "/dev/i2c-5", "connector": "DP-1", "manufacturer": "AUS", "serial": "S1", "product_line": "Gaming", "is_asus": True, "is_oled": True}
    monitors = {"ok": True, "monitors": [monitor, {"index": 1, "model": "x", "id": "y", "extra": 1}]}
    here = ["features", "raw 0x10", "-v list", "--no-cache list", "-b 5 list", "--sleep-mult 2 list"]
    lines = ["list", "get brightness", "-d é get brightness", "set brightness 40", "set brightness -5 -f", "profile apply Work", "profile apply", "--sleep-mult 1.0 list"]
    refused = [*lines, "list --json", "status", "status --json", "get brightness --json", "set brightness 40 --json", "profile apply Work --json"]
    done = {"list": monitors, "get": {"ok": True, "items": [item]}, "set": {"ok": True, "items": [item]}, "apply_profile": {"ok": True, "items": [{"text": "applied"}]}}
    yield Case(lines + here, ["pg27aqdm", "xg27uq"], app=done)
    yield Case(lines, ["pg27aqdm", "xg27uq"], app={**done, "get": {"ok": True, "items": [item, {**item, "text": ""}]}})
    for reply in ({"ok": False, "error": "no monitor 7, see 'list'"}, {"ok": False}, {"ok": False, "error": "unknown variant `list`, expected x"}):
        yield Case(refused, ["pg27aqdm", "xg27uq"], app={command: reply for command in ("list", "status", "get", "set", "apply_profile")})
    for address in ("", "127.0.0.1:1 token", "8.8.8.8:80 token", "localhost:80", "127.0.0.1", "[::1]:1", "nonsense"):
        yield Case(["list", "get brightness"], config={"daemon.addr": address})


def all_cases(args):
    # Some of these are complete commands, so there is a monitor to work on.
    yield from (Case([line], ["pg27aqdm"]) for line in usage_lines())
    yield from monitor_cases()
    yield from setting_cases(args)
    yield from fault_cases()
    yield from profile_cases()
    yield from device_cases()
    yield from system_cases()
    yield from network_cases()
    yield from firmware_found_cases(args)
    yield from app_cases()


# ---------------------------------------------------------------- a reader that goes away

def closed_pipe_problems(args):
    """`asusdisplay status | true` must end without a word."""
    problems = []
    for line in ("list", "--help", "-d all status", "-d all status --json", "features --all"):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder) / "run"
            prepare(root, Case([], ALL), args.new, None)
            env = {"PATH": "", "HOME": folder, "XDG_CONFIG_HOME": folder, "FAKE_MONITORS": str(root / "desk"), "FAKE_NO_WAIT": "1", "LD_PRELOAD": args.library}
            reader, writer = os.pipe()
            os.close(reader)
            done = subprocess.run([str(root / "program" / "asusdisplay"), *line.split()], env=env, stdout=writer, stderr=subprocess.PIPE, timeout=60)
            os.close(writer)
            if done.stderr:
                problems.append(f"  asusdisplay {line} with a closed pipe says: {show(done.stderr)}")
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("old", type=os.path.abspath)
    parser.add_argument("new", type=os.path.abspath)
    parser.add_argument("library", type=os.path.abspath)
    parser.add_argument("--only", help="only cases with a command line that contains this text")
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--limit", type=int, default=40, help="differences to show")
    args = parser.parse_args()

    cases = [c for c in all_cases(args) if not args.only or any(args.only in " ".join(map(str, step)) for step in c.steps)]
    problems = []
    # Processes, not threads: a program that is still being copied cannot be started, not even by accident by another thread.
    with tempfile.TemporaryDirectory() as folder, ProcessPoolExecutor(args.jobs) as pool:
        for found in pool.map(partial(compare, folder, args), enumerate(cases)):
            problems += found
    if not args.only:
        problems += closed_pipe_problems(args)
    print("\n\n".join(problems[:args.limit]))
    print(f"\n{sum(len(c.steps) for c in cases)} command lines in {len(cases)} cases, {len(problems)} differences")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
