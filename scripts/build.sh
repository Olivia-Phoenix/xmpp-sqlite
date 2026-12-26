#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [ ! -f build/wsl/build.ninja ]; then
  cmake -S . -B build/wsl -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc -DXS_WARNINGS_AS_ERRORS=ON
fi
cmake --build build/wsl
if [ "${1:-}" != "" ]; then
  ctest --test-dir build/wsl --output-on-failure -R "$1"
else
  ctest --test-dir build/wsl --output-on-failure
fi
