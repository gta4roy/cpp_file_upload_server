#!/usr/bin/env bash
# Configure and compile the file upload server (C++20, CMake, Boost.Beast).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_TYPE="${BUILD_TYPE:-Release}"

if ! command -v cmake >/dev/null 2>&1; then
  echo "cmake is required." >&2
  exit 1
fi
if ! command -v g++ >/dev/null 2>&1; then
  echo "g++ with C++20 support is required." >&2
  exit 1
fi

"$ROOT/scripts/download_deps.sh"

cmake -S "$ROOT" -B "$ROOT/build" -DCMAKE_BUILD_TYPE="$BUILD_TYPE"
cmake --build "$ROOT/build" --parallel

echo
echo "Built ${ROOT}/build/file_upload_server"
echo "Tests:      ./run_tests.sh"
echo "Foreground: ./run.sh"
echo "Background: ./start_server.sh"
echo "Stop:       ./stop_server.sh"
