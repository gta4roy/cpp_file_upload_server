#!/usr/bin/env bash
# Prepare this tree on a new machine and compile the server.
# Installs a C++20 compiler and CMake when they are missing, downloads Boost,
# then builds build/file_upload_server.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"
BUILD_TYPE="${BUILD_TYPE:-Release}"

run_root() {
  if [[ "$(id -u)" -eq 0 ]]; then
    "$@"
  elif command -v sudo >/dev/null 2>&1; then
    sudo "$@"
  else
    echo "Root privileges are required to install: $*" >&2
    exit 1
  fi
}

install_toolchain() {
  if command -v apt-get >/dev/null 2>&1; then
    run_root apt-get update
    run_root apt-get install -y build-essential cmake ca-certificates curl \
      libsqlite3-dev libssl-dev
  elif command -v dnf >/dev/null 2>&1; then
    run_root dnf install -y gcc-c++ cmake ca-certificates curl tar gzip which \
      sqlite-devel openssl-devel
  elif command -v yum >/dev/null 2>&1; then
    run_root yum install -y gcc-c++ cmake ca-certificates curl tar gzip which \
      sqlite-devel openssl-devel
  elif command -v pacman >/dev/null 2>&1; then
    run_root pacman -Sy --noconfirm base-devel cmake ca-certificates curl sqlite openssl
  elif command -v zypper >/dev/null 2>&1; then
    run_root zypper install -y gcc-c++ cmake ca-certificates curl tar gzip \
      sqlite3-devel libopenssl-devel
  else
    echo "Install g++ with C++20 support and CMake 3.20 or newer, then run ./setup.sh again." >&2
    exit 1
  fi
}

version_at_least() {
  local minimum="$1"
  local actual="$2"
  printf '%s\n%s\n' "$minimum" "$actual" | sort -C -V
}

missing=()
command -v g++ >/dev/null 2>&1 || missing+=(g++)
command -v cmake >/dev/null 2>&1 || missing+=(cmake)
if ((${#missing[@]} > 0)); then
  echo "Installing missing tools: ${missing[*]}"
  install_toolchain
fi

mkdir -p "${ROOT}/build"
cpp20_check="${ROOT}/build/.cpp20-check.o"
if ! g++ -std=c++20 -x c++ -c -o "${cpp20_check}" - <<'EOF'
int main() { return 0; }
EOF
then
  echo "The installed g++ cannot compile C++20." >&2
  exit 1
fi
rm -f "${cpp20_check}"

cmake_version="$(cmake --version | awk 'NR==1 { print $3 }')"
if ! version_at_least "3.20" "$cmake_version"; then
  echo "CMake 3.20 or newer is required. Found ${cmake_version}." >&2
  exit 1
fi

export BUILD_TYPE
"$ROOT/compile.sh"

echo
echo "Setup complete."
echo "  ./run.sh              # foreground"
echo "  ./start_server.sh     # background"
echo "  ./stop_server.sh      # stop the background server"
