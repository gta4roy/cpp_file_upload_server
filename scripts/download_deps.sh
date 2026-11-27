#!/usr/bin/env bash
# Provide Boost.Beast and Boost.JSON for this project.
#
# Order:
#   1. Reuse third_party/boost when it is already present.
#   2. Use a system install under /usr/include when both libraries are there.
#   3. On Debian/Ubuntu, download the Boost 1.83 development packages when apt knows them.
#   4. Otherwise download the Boost 1.83 source and build the static libraries.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="$ROOT/third_party/boost"
DEB_DIR="$ROOT/third_party/debs"
SRC_DIR="$ROOT/third_party/boost-src"
BOOST_VERSION="1.83.0"
BOOST_UNDERSCORE="1_83_0"
TARBALL_URL="https://archives.boost.io/release/${BOOST_VERSION}/source/boost_${BOOST_UNDERSCORE}.tar.gz"

boost_ready() {
  [[ -f "$DEST/usr/include/boost/beast/http.hpp" && -f "$DEST/usr/include/boost/json.hpp" ]] && return 0
  [[ -f "$DEST/include/boost/beast/http.hpp" && -f "$DEST/include/boost/json.hpp" ]] && return 0
  return 1
}

system_boost_ready() {
  [[ -f /usr/include/boost/beast/http.hpp && -f /usr/include/boost/json.hpp ]]
}

download_file() {
  local url="$1"
  local destination="$2"
  if command -v curl >/dev/null 2>&1; then
    curl -fL --retry 3 --retry-delay 2 -o "$destination" "$url"
  elif command -v wget >/dev/null 2>&1; then
    wget -O "$destination" "$url"
  else
    echo "curl or wget is required to download Boost." >&2
    exit 1
  fi
}

download_ubuntu_debs() {
  command -v apt-get >/dev/null 2>&1 || return 1
  command -v dpkg-deb >/dev/null 2>&1 || return 1
  apt-cache show libboost1.83-dev >/dev/null 2>&1 || return 1

  mkdir -p "$DEB_DIR"
  (
    cd "$DEB_DIR"
    apt-get download \
      libboost1.83-dev \
      libboost-json1.83-dev \
      libboost-json1.83.0 \
      libboost-container1.83-dev \
      libboost-container1.83.0 \
      libboost-system1.83-dev \
      libboost-system1.83.0
  )

  rm -rf "$DEST"
  mkdir -p "$DEST"
  local deb
  for deb in "$DEB_DIR"/*.deb; do
    dpkg-deb -x "$deb" "$DEST"
  done
  boost_ready
}

build_boost_from_source() {
  if ! command -v g++ >/dev/null 2>&1; then
    echo "g++ is required to build Boost from source." >&2
    exit 1
  fi

  local jobs tarball
  jobs="$(nproc 2>/dev/null || echo 1)"
  tarball="$ROOT/third_party/boost_${BOOST_UNDERSCORE}.tar.gz"
  mkdir -p "$ROOT/third_party"
  echo "Downloading Boost ${BOOST_VERSION} source..."
  download_file "$TARBALL_URL" "$tarball"

  rm -rf "$SRC_DIR" "$DEST"
  mkdir -p "$SRC_DIR"
  tar -xzf "$tarball" -C "$SRC_DIR" --strip-components=1
  rm -f "$tarball"

  echo "Building Boost.JSON, Boost.Container, and Boost.System..."
  (
    cd "$SRC_DIR"
    ./bootstrap.sh --prefix="$DEST" --with-libraries=json,container,system
    ./b2 install \
      --prefix="$DEST" \
      --layout=system \
      --with-json --with-container --with-system \
      link=static \
      runtime-link=shared \
      threading=multi \
      variant=release \
      -j"$jobs"
  )
  rm -rf "$SRC_DIR"

  if ! boost_ready; then
    echo "Boost headers were not found after the source build." >&2
    exit 1
  fi
  echo "Installed Boost ${BOOST_VERSION} into ${DEST}"
}

if boost_ready; then
  echo "Boost is already available at ${DEST}"
  exit 0
fi

if system_boost_ready; then
  echo "Using the system Boost headers in /usr/include"
  exit 0
fi

if download_ubuntu_debs; then
  echo "Downloaded Boost 1.83 development packages into ${DEST}"
  exit 0
fi

build_boost_from_source
