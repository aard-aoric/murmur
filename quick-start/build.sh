#!/bin/sh
# Builds Murmur into build/ (the OS scripts install what it needs first, then run this).
# QT_PREFIX: where Qt 6 is, when CMake cannot find it by itself (Homebrew, Qt's installer).
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release ${QT_PREFIX:+-DCMAKE_PREFIX_PATH="$QT_PREFIX"}
cmake --build build
echo "Built. Next: quick-start/import.sh <Aardwolf MUSHclient package .zip>, then ./run.sh"
