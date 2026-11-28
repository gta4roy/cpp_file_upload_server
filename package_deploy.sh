#!/usr/bin/env bash
# Build the server (if needed) and create a deployable tarball for Ubuntu hosts.
#
# Bundle layout:
#   file_upload_server-<ver>-linux-x86_64/
#     bin/file_upload_server
#     config/server.json
#     run.sh  start_server.sh  stop_server.sh
#     scripts/check_runtime.sh
#     scripts/install_runtime_deps.sh
#     DEPLOY.txt
#
# Runtime note: Boost / SQLite / OpenSSL are statically linked. Deploy hosts only
# need Ubuntu's libc6 + libstdc++6 (+ libgcc-s1), installed via
# scripts/install_runtime_deps.sh when missing.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DIST_DIR="${ROOT}/dist"
ARCH="$(uname -m)"
VERSION="$(sed -n 's/.*project(file_upload_server VERSION \([0-9.]*\).*/\1/p' "${ROOT}/CMakeLists.txt" | head -1)"
VERSION="${VERSION:-1.0.0}"
BUNDLE_NAME="file_upload_server-${VERSION}-linux-${ARCH}"
STAGE="${DIST_DIR}/${BUNDLE_NAME}"
TARBALL="${DIST_DIR}/${BUNDLE_NAME}.tar.gz"

echo "==> Compiling Release binary"
BUILD_TYPE=Release "${ROOT}/compile.sh"

BIN_SRC="${ROOT}/build/file_upload_server"
if [[ ! -x "${BIN_SRC}" ]]; then
  echo "Compiled binary not found at ${BIN_SRC}" >&2
  exit 1
fi

echo "==> Runtime linkage (expected: libc / libstdc++ / libgcc only)"
ldd "${BIN_SRC}" || true

# Fail the package step if unexpected third-party .so deps appear.
unexpected=0
while IFS= read -r line; do
  case "${line}" in
    *"linux-vdso.so"*|*"ld-linux"*|*"libc.so"*|*"libm.so"*|*"libstdc++.so"*|*"libgcc_s.so"*)
      ;;
    *"not found"*)
      echo "Unresolved dependency while packaging: ${line}" >&2
      unexpected=1
      ;;
    *)
      # Ignore empty lines / headers
      if [[ "${line}" == *".so"* ]]; then
        echo "Unexpected shared dependency (not packaged statically): ${line}" >&2
        unexpected=1
      fi
      ;;
  esac
done < <(ldd "${BIN_SRC}")
if [[ "${unexpected}" -ne 0 ]]; then
  echo "Refusing to create a deploy bundle with unresolved/extra shared libs." >&2
  exit 1
fi

echo "==> Staging ${STAGE}"
rm -rf "${STAGE}"
mkdir -p "${STAGE}/bin" "${STAGE}/config" "${STAGE}/scripts" "${STAGE}/data/files"

install -m 0755 "${BIN_SRC}" "${STAGE}/bin/file_upload_server"
install -m 0644 "${ROOT}/config/server.json" "${STAGE}/config/server.json"
install -m 0755 "${ROOT}/deploy/run.sh" "${STAGE}/run.sh"
install -m 0755 "${ROOT}/deploy/start_server.sh" "${STAGE}/start_server.sh"
install -m 0755 "${ROOT}/deploy/stop_server.sh" "${STAGE}/stop_server.sh"
install -m 0755 "${ROOT}/deploy/scripts/check_runtime.sh" "${STAGE}/scripts/check_runtime.sh"
install -m 0755 "${ROOT}/deploy/scripts/install_runtime_deps.sh" "${STAGE}/scripts/install_runtime_deps.sh"
install -m 0644 "${ROOT}/deploy/DEPLOY.txt" "${STAGE}/DEPLOY.txt"

# Record build identity for operators.
{
  echo "bundle=${BUNDLE_NAME}"
  echo "built_at=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "built_on=$(uname -srm)"
  echo "binary_sha256=$(sha256sum "${STAGE}/bin/file_upload_server" | awk '{print $1}')"
  echo "static_components=boost,sqlite,openssl"
  echo "shared_runtime=libc6,libstdc++6,libgcc-s1"
  echo "recommended_os=Ubuntu 24.04+ (glibc >= 2.38)"
} > "${STAGE}/BUILD_INFO.txt"

mkdir -p "${DIST_DIR}"
rm -f "${TARBALL}"
tar -C "${DIST_DIR}" -czf "${TARBALL}" "${BUNDLE_NAME}"

echo
echo "Deploy bundle ready:"
echo "  ${TARBALL}"
echo
echo "On the target Ubuntu host:"
echo "  tar -xzf $(basename "${TARBALL}")"
echo "  cd ${BUNDLE_NAME}"
echo "  sudo ./scripts/install_runtime_deps.sh   # if needed"
echo "  export FILE_SERVER_ENCRYPTION_KEY=\"\$(openssl rand -hex 32)\"  # optional"
echo "  ./start_server.sh"
