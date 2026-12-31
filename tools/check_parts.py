#!/usr/bin/env python3
"""Holds the code to the design in docs/ARCHITECTURE.md. Prints what breaks it and exits with 1.

    python3 tools/check_parts.py [BUILD]

- An #include may only reach the parts that src/PARTS allows.
- A function is at most 300 lines long, from its first line to its closing brace.
- BUILD is a folder of object files, such as build/linux. With it: a variable at file scope that changes has to be in src/PARTS, and a function
  that only its own file uses has to be static, so that a header shows what a module offers and nothing else.
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LONGEST = 300
# The system calls these.
STARTS = {"main", "wWinMain", "WinMain"}
problems = []


def read_parts():
    parts, state = {}, {}
    for line in (ROOT / "src/PARTS").read_text(encoding="utf-8").splitlines():
        if line.startswith("state "):
            _, file, name, _why = line.split(None, 3)
            state[(file, name)] = False
        elif line and not line.startswith("#"):
            part, may_use = line.split(":")
            parts[part] = set(may_use.split())
    return parts, state


def check_includes(parts):
    for path in sorted((ROOT / "src").rglob("*.[ch]")):
        file = path.relative_to(ROOT / "src")
        part = file.parts[0]
        if len(file.parts) == 1:
            continue
        if part not in parts:
            problems.append(f"src/{file}: the part {part} is not in src/PARTS")
            continue
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            found = re.match(r'#include "([^"]+)"', line)
            if not found or "/" not in found[1] or (path.parent / found[1]).exists():
                continue
            other = found[1].split("/")[0]
            if other != part and other not in parts[part]:
                problems.append(f"src/{file}:{number}: {part} may not use {other}")


def functions(lines):
    """Yields the name, first line and length of each function. The code is laid out by clang-format, so a body opens and closes in column 0."""
    start = None
    for number, line in enumerate(lines, 1):
        if start is None and re.match(r"[A-Za-z_]", line):
            start = number
        if start is None:
            continue
        if line.startswith("}"):
            head = " ".join(lines[start - 1 : number]).split("{")[0]
            name = re.search(r"(\w+)\s*\(", head)
            if name and "=" not in head:
                yield name[1], start, number - start + 1
            start = None
        elif line.endswith(";") and not line.startswith((" ", "\t")) or line.startswith("#"):
            start = None
        elif line.endswith(";") and not any("{" in earlier for earlier in lines[start - 1 : number]):
            start = None


def check_lengths():
    longest = ("", 0)
    for folder in ("src", "tests"):
        for path in sorted((ROOT / folder).rglob("*.[ch]")):
            for name, line, length in functions(path.read_text(encoding="utf-8").splitlines()):
                if length > longest[1]:
                    longest = (f"{name} in {path.relative_to(ROOT)}", length)
                if length > LONGEST:
                    problems.append(f"{path.relative_to(ROOT)}:{line}: {name} is {length} lines long, at most {LONGEST} are allowed")
    return longest


def check_objects(build, state):
    nm = "x86_64-w64-mingw32-nm" if build.name.startswith("windows") else "nm"
    # A build folder can still hold the objects of files that are gone.
    objects = [path for path in sorted(build.rglob("*.o")) if (ROOT / path.relative_to(build)).with_suffix(".c").exists()]
    used_by, defined = {}, []
    for path in objects:
        source = path.relative_to(build).with_suffix(".c")
        file = str(source.relative_to("src")) if source.parts[0] == "src" else None
        out = subprocess.run([nm, "-f", "sysv", str(path)], check=True, capture_output=True, text=True).stdout
        for line in out.splitlines():
            columns = [column.strip() for column in line.split("|")]
            # The address sanitizer of a DEBUG build adds a mark of its own to each global.
            if len(columns) != 7 or columns[0] == "Name" or columns[0].startswith("__odr_asan."):
                continue
            name, kind, section = columns[0], columns[2], columns[6]
            if kind == "U":
                used_by.setdefault(name, set()).add(path)
            elif file and kind in "bBdDsS" and re.match(r"\.(data|bss|tdata|tbss)(?!\.rel\.ro)", section) and not name.startswith((".", "__odr_asan.")):
                name = re.sub(r"\.\d+$", "", name)
                if (file, name) in state:
                    state[(file, name)] = True
                else:
                    problems.append(f"src/{file}: {name} is at file scope and changes, and src/PARTS doesn't list it")
            elif file and kind == "T":
                defined.append((name, path, file))
    # Some functions of the shared files are only for the other system, so this is looked at on one.
    # Not every test program is built each time, so the tests are looked at as text.
    tests = "".join(test.read_text() for test in sorted((ROOT / "tests").glob("*.c")))
    for name, path, file in defined if nm == "nm" else []:
        if name not in STARTS and not used_by.get(name, set()) - {path} and f"{name}(" not in tests:
            problems.append(f"src/{file}: only this file uses {name}(), so it should be static")
    for (file, name), seen in state.items():
        if (build / "src" / file).with_suffix(".o").exists() and not seen:
            problems.append(f"src/PARTS lists {name} in {file}, which has no such variable")


def main():
    parts, state = read_parts()
    check_includes(parts)
    longest = check_lengths()
    if len(sys.argv) > 1:
        check_objects(Path(sys.argv[1]), state)
    for problem in problems:
        print("FAIL", problem)
    print(f"check_parts: {len(problems)} problems, the longest function is {longest[0]} with {longest[1]} lines")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
