#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root="$(cd .. && pwd)"
if [ ! -f build/consumers/build.ninja ]; then
  cmake -S tests/consumers -B build/consumers -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc \
    -DXS_WARNINGS_AS_ERRORS=ON \
    -DXMPP_SQLITE_DIR="$root/xmpp-sqlite" \
    -DXMPP_AUTH_DIR="$root/xmpp-auth" \
    -DXMPP_PERSISTENCE_DIR="$root/xmpp-persistence" \
    -DXMPP_I18N_DIR="$root/xmpp-i18n"
fi
cmake --build build/consumers
ctest --test-dir build/consumers --output-on-failure
