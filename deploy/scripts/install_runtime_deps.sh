#!/usr/bin/env bash
# Install Ubuntu host runtime packages required by the deploy binary.
#
# The server statically links Boost, SQLite, and OpenSSL. At runtime it only
# needs the system C/C++ libraries that ship with Ubuntu:
#   libc6, libstdc++6, libgcc-s1
set -euo pipefail

run_root() {
  if [[ "$(id -u)" -eq 0 ]]; then
    "$@"
  elif command -v sudo >/dev/null 2>&1; then
    sudo "$@"
  else
    echo "Root privileges are required to install packages." >&2
    exit 1
  fi
}

if ! command -v apt-get >/dev/null 2>&1; then
  echo "This script supports Ubuntu/Debian hosts with apt-get." >&2
  echo "Ensure libc6, libstdc++6, and libgcc-s1 are installed for your OS." >&2
  exit 1
fi

echo "Installing Ubuntu runtime packages for file_upload_server..."
run_root apt-get update
run_root apt-get install -y --no-install-recommends \
  libc6 \
  libstdc++6 \
  libgcc-s1 \
  ca-certificates

echo
echo "Runtime packages installed."
echo "Optional: export FILE_SERVER_ENCRYPTION_KEY as 64 hex characters for encrypted uploads."
echo "Start with: ./start_server.sh   or   ./run.sh"
