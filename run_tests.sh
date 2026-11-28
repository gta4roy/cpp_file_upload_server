#!/usr/bin/env bash
# Build and run the unit/integration test suite.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_TYPE="${BUILD_TYPE:-Release}"

"$ROOT/compile.sh"
ctest --test-dir "$ROOT/build" --output-on-failure
