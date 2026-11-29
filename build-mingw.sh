#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMAGE_TAG="reshade-vibepollo-mingw:latest"

if command -v x86_64-w64-mingw32-g++-posix >/dev/null 2>&1 || command -v x86_64-w64-mingw32-g++ >/dev/null 2>&1; then
  CXX_BIN="$(command -v x86_64-w64-mingw32-g++-posix || command -v x86_64-w64-mingw32-g++)"
  cmake -B "${ROOT_DIR}/build-win64" -S "${ROOT_DIR}" \
    -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_CXX_COMPILER="${CXX_BIN}" \
    -DRESHADE_VIBEPOLLO_BUILD_TESTS=OFF \
    -DRESHADE_VIBEPOLLO_BUILD_ADDON=ON
  cmake --build "${ROOT_DIR}/build-win64"
  ls -lh "${ROOT_DIR}/build-win64/vibepollo_stereo3d.addon64"
  exit 0
fi

CONTAINER_BIN="${CONTAINER_BIN:-}"
if [[ -z "${CONTAINER_BIN}" ]]; then
  if command -v podman >/dev/null 2>&1; then
    CONTAINER_BIN=podman
  elif command -v docker >/dev/null 2>&1; then
    CONTAINER_BIN=docker
  else
    echo "Neither x86_64-w64-mingw32-g++ nor podman/docker found." >&2
    exit 1
  fi
fi

"${CONTAINER_BIN}" build -f "${ROOT_DIR}/Dockerfile.mingw" -t "${IMAGE_TAG}" "${ROOT_DIR}"
"${CONTAINER_BIN}" run --rm -v "${ROOT_DIR}:/src:Z" -w /src "${IMAGE_TAG}" bash -lc '
  CXX_BIN="$(command -v x86_64-w64-mingw32-g++-posix || command -v x86_64-w64-mingw32-g++)"
  cmake -B /src/build-win64 -G Ninja \
    -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_CXX_COMPILER="${CXX_BIN}" \
    -DRESHADE_VIBEPOLLO_BUILD_TESTS=OFF \
    -DRESHADE_VIBEPOLLO_BUILD_ADDON=ON &&
  cmake --build /src/build-win64
'
ls -lh "${ROOT_DIR}/build-win64/vibepollo_stereo3d.addon64"
