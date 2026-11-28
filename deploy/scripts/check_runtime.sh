#!/usr/bin/env bash
# Verify the deploy host can load the file_upload_server binary.
# Boost, SQLite, and OpenSSL are linked statically into the binary.
# Only the system C/C++ runtime is required at deploy time.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="${ROOT}/bin/file_upload_server"

if [[ ! -x "${BIN}" ]]; then
  echo "Binary not found: ${BIN}" >&2
  exit 1
fi

if ! command -v ldd >/dev/null 2>&1; then
  echo "ldd is required to check shared libraries." >&2
  exit 1
fi

missing=0
while IFS= read -r line; do
  if [[ "${line}" == *"not found"* ]]; then
    echo "Missing shared library: ${line}" >&2
    missing=1
  fi
done < <(ldd "${BIN}")

if [[ "${missing}" -ne 0 ]]; then
  echo "Install the Ubuntu runtime packages, then retry:" >&2
  echo "  sudo ${ROOT}/scripts/install_runtime_deps.sh" >&2
  exit 1
fi

# Confirm the dynamic loader can map the binary (catches old glibc/libstdc++).
if ! ldd "${BIN}" >/dev/null 2>&1; then
  echo "The dynamic loader rejected the binary on this host." >&2
  echo "This build targets Ubuntu 24.04+ (glibc >= 2.38)." >&2
  echo "Rebuild on the deployment OS, or upgrade the host runtime." >&2
  exit 1
fi

exit 0
