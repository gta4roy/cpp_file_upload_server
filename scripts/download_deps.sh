#!/usr/bin/env bash
# Provide Boost.Beast / Boost.JSON, SQLite, and OpenSSL for this project.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BOOST_DEST="$ROOT/third_party/boost"
BOOST_DEB_DIR="$ROOT/third_party/debs"
BOOST_SRC_DIR="$ROOT/third_party/boost-src"
SYSDEPS_DEST="$ROOT/third_party/sysdeps"
SYSDEPS_DEB_DIR="$ROOT/third_party/sysdeps-debs"
BOOST_VERSION="1.83.0"
BOOST_UNDERSCORE="1_83_0"
TARBALL_URL="https://archives.boost.io/release/${BOOST_VERSION}/source/boost_${BOOST_UNDERSCORE}.tar.gz"

download_file() {
  local url="$1"
  local destination="$2"
  if command -v curl >/dev/null 2>&1; then
    curl -fL --retry 3 --retry-delay 2 -o "$destination" "$url"
  elif command -v wget >/dev/null 2>&1; then
    wget -O "$destination" "$url"
  else
    echo "curl or wget is required to download dependencies." >&2
    exit 1
  fi
}

boost_ready() {
  [[ -f "$BOOST_DEST/usr/include/boost/beast/http.hpp" && -f "$BOOST_DEST/usr/include/boost/json.hpp" ]] && return 0
  [[ -f "$BOOST_DEST/include/boost/beast/http.hpp" && -f "$BOOST_DEST/include/boost/json.hpp" ]] && return 0
  return 1
}

system_boost_ready() {
  [[ -f /usr/include/boost/beast/http.hpp && -f /usr/include/boost/json.hpp ]]
}

sysdeps_ready() {
  [[ -f "$SYSDEPS_DEST/usr/include/sqlite3.h" && -f "$SYSDEPS_DEST/usr/include/openssl/evp.h" ]]
}

system_sysdeps_ready() {
  [[ -f /usr/include/sqlite3.h && -f /usr/include/openssl/evp.h ]]
}

ensure_boost() {
  if boost_ready; then
    echo "Boost is already available at ${BOOST_DEST}"
    return 0
  fi
  if system_boost_ready; then
    echo "Using the system Boost headers in /usr/include"
    return 0
  fi

  if command -v apt-get >/dev/null 2>&1 && command -v dpkg-deb >/dev/null 2>&1 \
    && apt-cache show libboost1.83-dev >/dev/null 2>&1; then
    mkdir -p "$BOOST_DEB_DIR"
    (
      cd "$BOOST_DEB_DIR"
      apt-get download \
        libboost1.83-dev \
        libboost-json1.83-dev \
        libboost-json1.83.0 \
        libboost-container1.83-dev \
        libboost-container1.83.0 \
        libboost-system1.83-dev \
        libboost-system1.83.0
    )
    rm -rf "$BOOST_DEST"
    mkdir -p "$BOOST_DEST"
    local deb
    for deb in "$BOOST_DEB_DIR"/*.deb; do
      dpkg-deb -x "$deb" "$BOOST_DEST"
    done
    if boost_ready; then
      echo "Downloaded Boost 1.83 development packages into ${BOOST_DEST}"
      return 0
    fi
  fi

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

  rm -rf "$BOOST_SRC_DIR" "$BOOST_DEST"
  mkdir -p "$BOOST_SRC_DIR"
  tar -xzf "$tarball" -C "$BOOST_SRC_DIR" --strip-components=1
  rm -f "$tarball"

  echo "Building Boost.JSON, Boost.Container, and Boost.System..."
  (
    cd "$BOOST_SRC_DIR"
    ./bootstrap.sh --prefix="$BOOST_DEST" --with-libraries=json,container,system
    ./b2 install \
      --prefix="$BOOST_DEST" \
      --layout=system \
      --with-json --with-container --with-system \
      link=static \
      runtime-link=shared \
      threading=multi \
      variant=release \
      -j"$jobs"
  )
  rm -rf "$BOOST_SRC_DIR"

  if ! boost_ready; then
    echo "Boost headers were not found after the source build." >&2
    exit 1
  fi
  echo "Installed Boost ${BOOST_VERSION} into ${BOOST_DEST}"
}

ensure_sysdeps() {
  if sysdeps_ready; then
    echo "SQLite and OpenSSL are already available at ${SYSDEPS_DEST}"
    return 0
  fi
  if system_sysdeps_ready; then
    echo "Using system SQLite and OpenSSL headers in /usr/include"
    return 0
  fi

  if ! command -v apt-get >/dev/null 2>&1 || ! command -v dpkg-deb >/dev/null 2>&1; then
    echo "Install libsqlite3-dev and libssl-dev (or equivalent), then re-run." >&2
    exit 1
  fi

  mkdir -p "$SYSDEPS_DEB_DIR"
  (
    cd "$SYSDEPS_DEB_DIR"
    # Prefer the versioned OpenSSL runtime package names used on Ubuntu 24.04.
    if apt-cache show libssl3t64 >/dev/null 2>&1; then
      apt-get download libsqlite3-dev libsqlite3-0 libssl-dev libssl3t64
    else
      apt-get download libsqlite3-dev libsqlite3-0 libssl-dev libssl3
    fi
  )
  rm -rf "$SYSDEPS_DEST"
  mkdir -p "$SYSDEPS_DEST"
  local deb
  for deb in "$SYSDEPS_DEB_DIR"/*.deb; do
    dpkg-deb -x "$deb" "$SYSDEPS_DEST"
  done
  if ! sysdeps_ready; then
    echo "SQLite/OpenSSL headers were not found after package extraction." >&2
    exit 1
  fi
  echo "Downloaded SQLite and OpenSSL into ${SYSDEPS_DEST}"
}

ensure_boost
ensure_sysdeps
