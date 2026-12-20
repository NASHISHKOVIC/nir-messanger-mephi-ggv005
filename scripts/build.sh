#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
preset="${1:-asan}"

cmake --preset "$preset"
cmake --build --preset "$preset"
if [[ "$preset" != "release" ]]; then
    ctest --preset "$preset"
fi
