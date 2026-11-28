#!/usr/bin/env bash
# Start the file upload server in the background (deploy bundle).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="${ROOT}/bin/file_upload_server"
CONFIG="${1:-${ROOT}/config/server.json}"
PID_FILE="${ROOT}/server.pid"
LOG_DIR="${ROOT}/logs"
LOG_FILE="${LOG_DIR}/server.log"

if [[ ! -x "${BIN}" ]]; then
  echo "Server binary not found at ${BIN}" >&2
  exit 1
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

if [[ -f "${PID_FILE}" ]]; then
  existing_pid="$(cat "${PID_FILE}" 2>/dev/null || true)"
  if [[ -n "${existing_pid}" ]] && kill -0 "${existing_pid}" 2>/dev/null; then
    echo "Server already running (pid ${existing_pid}). Stop it with ./stop_server.sh first." >&2
    exit 1
  fi
  rm -f "${PID_FILE}"
fi

mkdir -p "${LOG_DIR}" "${ROOT}/data/files"
echo "----- start $(date -Is) config ${CONFIG} -----" >> "${LOG_FILE}"
start_line="$(wc -l < "${LOG_FILE}" | tr -d ' ')"

cd "${ROOT}"
nohup "${BIN}" "${CONFIG}" >> "${LOG_FILE}" 2>&1 &
server_pid=$!
echo "${server_pid}" > "${PID_FILE}"

ready=0
for _ in $(seq 1 50); do
  if ! kill -0 "${server_pid}" 2>/dev/null; then
    echo "Server exited during startup. Check ${LOG_FILE}." >&2
    rm -f "${PID_FILE}"
    exit 1
  fi
  if tail -n +"${start_line}" "${LOG_FILE}" | grep -q "Listening on"; then
    ready=1
    break
  fi
  sleep 0.1
done

if [[ "${ready}" -ne 1 ]]; then
  echo "Server did not report that it is listening. Check ${LOG_FILE}." >&2
  kill -TERM "${server_pid}" 2>/dev/null || true
  rm -f "${PID_FILE}"
  exit 1
fi

host="$(sed -n 's/.*"host"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "${CONFIG}" | head -1)"
port="$(sed -n 's/.*"port"[[:space:]]*:[[:space:]]*\([0-9][0-9]*\).*/\1/p' "${CONFIG}" | head -1)"
echo "Server started (pid ${server_pid}) on ${host:-0.0.0.0}:${port:-8080}"
echo "Log: ${LOG_FILE}"
