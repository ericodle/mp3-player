#!/bin/sh
# Fetches the LVGL release the simulator builds against (same as the firmware).
set -e
cd "$(dirname "$0")"
[ -e third_party/lvgl/lvgl.h ] || git -c advice.detachedHead=false clone -q --depth 1 -b v9.4.0 https://github.com/lvgl/lvgl.git third_party/lvgl
