#!/bin/sh
# Checks what finished programs ask of the system they run on: no newer glibc than promised, and no library besides it.
#   packaging/linux/check_programs.sh 2.35 build/linux/asusdisplay build/linux/asusdisplay-gui
set -eu
export LC_ALL=C
limit="GLIBC_$1"
shift

for program in "$@"; do
    highest="$(readelf --version-info "$program" | grep -oE 'GLIBC_[0-9.]+' | sort -uV | tail -n 1)"
    echo "$program: needs $highest"
    if [ "$(printf '%s\n' "$limit" "$highest" | sort -V | tail -n 1)" != "$limit" ]; then
        echo "error: $program must run with $limit" >&2
        exit 1
    fi
    others="$(readelf -d "$program" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | grep -vE '^(libc|libm|libpthread|ld-linux-x86-64)\.so\.' || true)"
    if [ -n "$others" ]; then
        echo "error: $program links to" $others >&2
        exit 1
    fi
done
