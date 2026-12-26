#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root="$(cd .. && pwd)"
prefix="${MBEDTLS_PREFIX:-$HOME/.local/mbedtls-3.6.4}"
cmake -S tests/consumers -B build/consumers -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc \
  -DXS_WARNINGS_AS_ERRORS=ON \
  -DXMPP_SQLITE_DIR="$root/xmpp-sqlite" \
  -DXMPP_AUTH_DIR="$root/xmpp-auth" \
  -DXMPP_PERSISTENCE_DIR="$root/xmpp-persistence" \
  -DXMPP_I18N_DIR="$root/xmpp-i18n" \
  -DXMPP_CRYPTO_DIR="$root/xmpp-crypto" \
  -DOP_HASHTABLE_DIR="$root/op_hashtable" \
  -DCMAKE_PREFIX_PATH="$prefix"
cmake --build build/consumers
ctest --test-dir build/consumers --output-on-failure
