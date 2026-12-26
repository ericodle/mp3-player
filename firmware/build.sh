#!/bin/sh
# Builds the firmware in Docker; nothing to install. Extra arguments go to idf.py.
cd "$(dirname "$0")" && exec docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$PWD":/project -w /project espressif/idf:v5.5.2 idf.py "${@:-build}"
