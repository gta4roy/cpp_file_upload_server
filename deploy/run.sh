#!/usr/bin/env bash
# Run the file upload server in the foreground (deploy bundle).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="${ROOT}/bin/file_upload_server"
CONFIG="${1:-${ROOT}/config/server.json}"

if [[ ! -x "${BIN}" ]]; then
  echo "Server binary not found at ${BIN}" >&2
  exit 1
fi

if [[ "${CONFIG}" == "-h" || "${CONFIG}" == "--help" ]]; then
  exec "${BIN}" --help
fi

if [[ ! -f "${CONFIG}" ]]; then
  echo "Config file not found: ${CONFIG}" >&2
  exit 1
fi

if [[ -x "${ROOT}/scripts/check_runtime.sh" ]]; then
  "${ROOT}/scripts/check_runtime.sh" || {
    echo "Runtime check failed. On Ubuntu run: sudo ./scripts/install_runtime_deps.sh" >&2
    exit 1
  }
fi

cd "${ROOT}"
exec "${BIN}" "${CONFIG}"
