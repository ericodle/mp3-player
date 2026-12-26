#!/bin/sh
# Joins the bootloader, partition table, and app into one file to flash at 0x0.
set -e
cd "$(dirname "$0")"
mkdir -p ../dist
./build.sh merge-bin -o mp3-player-firmware.bin
cp build/mp3-player-firmware.bin ../dist/
ls -l ../dist/mp3-player-firmware.bin
