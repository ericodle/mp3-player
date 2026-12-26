#!/bin/sh
# Builds and runs the core tests, plain and with memory checks. Needs ffmpeg.
set -e
cd "$(dirname "$0")/.."
sim/get_lvgl.sh
cmake -S sim -B sim/build >/dev/null
cmake --build sim/build -j"$(nproc)"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
tests/make_fixtures.sh "$tmp/a"
cp -r "$tmp/a" "$tmp/b"
sim/build/core_test "$tmp/a"
sim/build/core_test_asan "$tmp/b"
printf 'scroll 1\nselect\nselect\nwait 500\nnext\nmenu\nstatus\n' > "$tmp/script"
sim/build/sim "$tmp/a" --script "$tmp/script"
