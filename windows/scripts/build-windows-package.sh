#!/usr/bin/env bash
# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Cross-compiles VoxNexusOpenASR.exe (PE32+ x86-64 GUI) using MinGW-w64 POSIX
# threads, verifies zero MinGW runtime DLL leaks via objdump -p, and packages:
#   VoxNexus-OpenASR-v0.1.0-windows-x64.zip (+ .sha256)
#
# Environment variables:
#   OUTPUT_DIR         Output folder for .zip and .sha256 (default: windows/dist)
#   LOCAL_RELEASE_DIR  Optional local folder containing VoxNexus-sherpa-mnn tarballs
#   USE_DOCKER         Set to 1 to run build inside ubuntu:22.04 container

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WIN_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
REPO_ROOT="$(cd "${WIN_ROOT}/.." && pwd)"
APP_VERSION="${APP_VERSION:-v0.1.0}"
OUTPUT_DIR="${OUTPUT_DIR:-${WIN_ROOT}/dist}"
PKG_NAME="VoxNexus-OpenASR-${APP_VERSION}-windows-x64"

if [[ "${USE_DOCKER:-0}" == "1" && "${IN_MINGW_CONTAINER:-0}" != "1" ]]; then
  mkdir -p "${OUTPUT_DIR}"
  DOCKER_REL_MOUNT=()
  if [[ -n "${LOCAL_RELEASE_DIR:-}" && -d "${LOCAL_RELEASE_DIR}" ]]; then
    DOCKER_REL_MOUNT=(-v "${LOCAL_RELEASE_DIR}:/sdk-releases:ro" -e "LOCAL_RELEASE_DIR=/sdk-releases")
  fi
  echo "[build-windows-package] Launching ubuntu:22.04 MinGW-w64 cross-build container ..."
  docker run --rm \
    -v "${REPO_ROOT}:/workspace" \
    -v "${OUTPUT_DIR}:/out" \
    "${DOCKER_REL_MOUNT[@]}" \
    -e IN_MINGW_CONTAINER=1 \
    -e APP_VERSION="${APP_VERSION}" \
    -e OUTPUT_DIR=/out \
    ubuntu:22.04 bash -lc "
      set -euo pipefail
      export DEBIAN_FRONTEND=noninteractive
      apt-get update -qq
      apt-get install -y -qq --no-install-recommends \
        build-essential cmake ca-certificates curl zip binutils file \
        gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 >/dev/null
      /workspace/windows/scripts/build-windows-package.sh
    "
  exit 0
fi

clean_tree() {
  local p="$1"
  if [[ -e "${p}" ]]; then
    find "${p}" -delete
  fi
}

"${SCRIPT_DIR}/fetch-prebuilt-sdk.sh"

SDK_DIR="${WIN_ROOT}/third_party/windows-x64"
BUILD_DIR="${WIN_ROOT}/build/windows-x64"
STAGE_PARENT="${WIN_ROOT}/build/stage-win64"
STAGE_DIR="${STAGE_PARENT}/${PKG_NAME}"

clean_tree "${BUILD_DIR}"
clean_tree "${STAGE_PARENT}"
mkdir -p "${BUILD_DIR}" "${STAGE_DIR}" "${OUTPUT_DIR}"

MINGW_CC="x86_64-w64-mingw32-gcc-posix"
MINGW_CXX="x86_64-w64-mingw32-g++-posix"
if ! command -v "${MINGW_CXX}" >/dev/null 2>&1; then
  MINGW_CC="x86_64-w64-mingw32-gcc"
  MINGW_CXX="x86_64-w64-mingw32-g++"
fi

cmake -S "${WIN_ROOT}" -B "${BUILD_DIR}" \
  -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
  -DCMAKE_C_COMPILER="${MINGW_CC}" \
  -DCMAKE_CXX_COMPILER="${MINGW_CXX}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DSHERPA_MNN_SDK_DIR="${SDK_DIR}"

cmake --build "${BUILD_DIR}" --parallel "$(nproc 2>/dev/null || echo 4)"

x86_64-w64-mingw32-strip --strip-unneeded "${BUILD_DIR}/VoxNexusOpenASR.exe"

echo "[build-windows-package] Auditing PE32+ DLL import table on VoxNexusOpenASR.exe ..."
DLL_LIST="$(x86_64-w64-mingw32-objdump -p "${BUILD_DIR}/VoxNexusOpenASR.exe" | awk '/DLL Name:/ {print $3}')"
echo "${DLL_LIST}" | sed 's/^/  -> /'

while IFS= read -r dll; do
  [[ -z "${dll}" ]] && continue
  dll_lower="$(echo "${dll}" | tr '[:upper:]' '[:lower:]')"
  case "${dll_lower}" in
    libsherpa-mnn-c-api.dll|\
    kernel32.dll|user32.dll|gdi32.dll|gdiplus.dll|winmm.dll|winhttp.dll|\
    comdlg32.dll|ole32.dll|shell32.dll|psapi.dll|msvcrt.dll|advapi32.dll|shlwapi.dll)
      ;;
    *)
      echo "[build-windows-package] ERROR: Disallowed external DLL dependency: ${dll}" >&2
      exit 1
      ;;
  esac
done <<< "${DLL_LIST}"

mkdir -p \
  "${STAGE_DIR}/vad" \
  "${STAGE_DIR}/samples" \
  "${STAGE_DIR}/licenses" \
  "${STAGE_DIR}/assets"

cp "${BUILD_DIR}/VoxNexusOpenASR.exe" "${STAGE_DIR}/VoxNexusOpenASR.exe"
cp "${SDK_DIR}/bin/libMNN.dll" "${STAGE_DIR}/libMNN.dll"
cp "${SDK_DIR}/bin/libsherpa-mnn-c-api.dll" "${STAGE_DIR}/libsherpa-mnn-c-api.dll"

RES_SRC="${REPO_ROOT}/macos/VoxNexusOpenASR/Resources"
cp "${SDK_DIR}/silero_vad.mnn" "${STAGE_DIR}/vad/silero_vad.mnn"
cp "${RES_SRC}/sample_zh_16k.wav" "${STAGE_DIR}/samples/sample_zh_16k.wav"
cp "${RES_SRC}/sample_en_16k.wav" "${STAGE_DIR}/samples/sample_en_16k.wav"
cp "${RES_SRC}/MODEL_LICENSE_DEFAULT.txt" "${STAGE_DIR}/licenses/"
cp "${RES_SRC}/MODEL_NOTICE_ZH.txt" "${STAGE_DIR}/licenses/"
cp "${RES_SRC}/MODEL_NOTICE_EN.txt" "${STAGE_DIR}/licenses/"
cp "${RES_SRC}/THIRD_PARTY_NOTICES.txt" "${STAGE_DIR}/licenses/"
cp "${RES_SRC}/LICENSE_SILERO_VAD.txt" "${STAGE_DIR}/licenses/"
cp "${RES_SRC}/voxnexus-logo-dark.png" "${STAGE_DIR}/assets/voxnexus-logo-dark.png"

cp "${REPO_ROOT}/LICENSE" "${STAGE_DIR}/LICENSE"
cp "${REPO_ROOT}/NOTICE" "${STAGE_DIR}/NOTICE"
cp "${WIN_ROOT}/README.md" "${STAGE_DIR}/README.md"

UNEXPECTED_MNN="$(find "${STAGE_DIR}" -name '*.mnn' ! -name 'silero_vad.mnn')"
if [[ -n "${UNEXPECTED_MNN}" ]]; then
  echo "[build-windows-package] ERROR: Unexpected bundled ASR .mnn weights found:" >&2
  echo "${UNEXPECTED_MNN}" >&2
  exit 1
fi

OUT_ZIP="${OUTPUT_DIR}/${PKG_NAME}.zip"
clean_tree "${OUT_ZIP}"
(
  cd "${STAGE_PARENT}"
  zip -rq "${OUT_ZIP}" "${PKG_NAME}"
)

(
  cd "${OUTPUT_DIR}"
  sha256sum "${PKG_NAME}.zip" > "${PKG_NAME}.zip.sha256"
)

echo "[build-windows-package] Packaged ${OUT_ZIP}"
cat "${OUTPUT_DIR}/${PKG_NAME}.zip.sha256"
