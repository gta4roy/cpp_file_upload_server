#!/usr/bin/env bash
# Run the file upload server in the foreground.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="${ROOT}/build/file_upload_server"
CONFIG="${1:-${ROOT}/config/server.json}"

if [[ ! -x "${BIN}" ]]; then
  echo "Server binary not found at ${BIN}" >&2
  echo "Run ./setup.sh first." >&2
  exit 1
fi

if [[ "${CONFIG}" == "-h" || "${CONFIG}" == "--help" ]]; then
  exec "${BIN}" --help
fi

if [[ ! -f "${CONFIG}" ]]; then
  echo "Config file not found: ${CONFIG}" >&2
  exit 1
fi

cd "${ROOT}"
exec "${BIN}" "${CONFIG}"
