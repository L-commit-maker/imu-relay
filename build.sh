#!/bin/bash
# build script: cmake + run
set -e
cd "$(dirname "$0")"
mkdir -p build
cmake -B build -S . >/dev/null
cmake --build build
echo "---- run ----"
./build/relay data/imu.csv
