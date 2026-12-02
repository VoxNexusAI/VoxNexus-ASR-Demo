#!/usr/bin/env bash
# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Builds the native GTK3 voxnexus-openasr binary (targeting glibc 2.35 / Ubuntu 22.04+)
# and packages a self-contained tarball:
#   VoxNexus-OpenASR-v0.1.0-linux-<x64|arm64>.tar.gz (+ .sha256)
#
# Environment variables:
#   TARGET_ARCH        x64 | arm64 (auto-detected if omitted)
#   OUTPUT_DIR         Output folder for .tar.gz and .sha256 (default: linux/dist)
#   LOCAL_RELEASE_DIR  Optional local folder containing VoxNexus-sherpa-mnn tarballs
#   USE_DOCKER         Set to 1 to run build inside ubuntu:22.04 container

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LINUX_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
REPO_ROOT="$(cd "${LINUX_ROOT}/.." && pwd)"
APP_VERSION="${APP_VERSION:-v0.1.0}"

if [[ -z "${TARGET_ARCH:-}" ]]; then
  case "$(uname -m)" in
    aarch64|arm64) TARGET_ARCH="arm64" ;;
    x86_64|amd64)  TARGET_ARCH="x64" ;;
    *)
      echo "[build-linux-package] Unsupported host machine $(uname -m)" >&2
      exit 1
      ;;
  esac
fi

OUTPUT_DIR="${OUTPUT_DIR:-${LINUX_ROOT}/dist}"
PKG_NAME="VoxNexus-OpenASR-${APP_VERSION}-linux-${TARGET_ARCH}"

if [[ "${USE_DOCKER:-0}" == "1" && "${IN_UBUNTU2204_CONTAINER:-0}" != "1" ]]; then
  DOCKER_PLATFORM="linux/amd64"
  if [[ "${TARGET_ARCH}" == "arm64" ]]; then
    DOCKER_PLATFORM="linux/arm64"
  fi
  mkdir -p "${OUTPUT_DIR}"
  DOCKER_REL_MOUNT=()
  if [[ -n "${LOCAL_RELEASE_DIR:-}" && -d "${LOCAL_RELEASE_DIR}" ]]; then
    DOCKER_REL_MOUNT=(-v "${LOCAL_RELEASE_DIR}:/sdk-releases:ro" -e "LOCAL_RELEASE_DIR=/sdk-releases")
  fi
  echo "[build-linux-package] Launching ubuntu:22.04 (${DOCKER_PLATFORM}) build container ..."
  docker run --rm --platform "${DOCKER_PLATFORM}" \
    -v "${REPO_ROOT}:/workspace" \
    -v "${OUTPUT_DIR}:/out" \
    "${DOCKER_REL_MOUNT[@]}" \
    -e IN_UBUNTU2204_CONTAINER=1 \
    -e TARGET_ARCH="${TARGET_ARCH}" \
    -e APP_VERSION="${APP_VERSION}" \
    -e OUTPUT_DIR=/out \
    ubuntu:22.04 bash -lc "
      set -euo pipefail
      export DEBIAN_FRONTEND=noninteractive
      apt-get update -qq
      apt-get install -y -qq --no-install-recommends \
        build-essential cmake pkg-config ca-certificates curl binutils file \
        libgtk-3-dev zlib1g-dev >/dev/null
      /workspace/linux/scripts/build-linux-package.sh
    "
  exit 0
fi

clean_tree() {
  local p="$1"
  if [[ -e "${p}" ]]; then
    find "${p}" -delete
  fi
}

TARGET_ARCH="${TARGET_ARCH}" "${SCRIPT_DIR}/fetch-prebuilt-sdk.sh"

SDK_DIR="${LINUX_ROOT}/third_party/linux-${TARGET_ARCH}"
BUILD_DIR="${LINUX_ROOT}/build/linux-${TARGET_ARCH}"
STAGE_PARENT="${LINUX_ROOT}/build/stage-${TARGET_ARCH}"
STAGE_DIR="${STAGE_PARENT}/${PKG_NAME}"

clean_tree "${BUILD_DIR}"
clean_tree "${STAGE_PARENT}"
mkdir -p "${BUILD_DIR}" "${STAGE_DIR}" "${OUTPUT_DIR}"

cmake -S "${LINUX_ROOT}" -B "${BUILD_DIR}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DTARGET_ARCH="${TARGET_ARCH}" \
  -DSHERPA_MNN_SDK_DIR="${SDK_DIR}"

cmake --build "${BUILD_DIR}" --parallel "$(nproc 2>/dev/null || echo 4)"

strip --strip-unneeded "${BUILD_DIR}/voxnexus-openasr"

echo "[build-linux-package] Auditing ELF RPATH and GNU_STACK on voxnexus-openasr ..."
if ! readelf -d "${BUILD_DIR}/voxnexus-openasr" | grep -E "RPATH.*\\\$ORIGIN/../lib" >/dev/null; then
  echo "[build-linux-package] ERROR: Missing DT_RPATH \$ORIGIN/../lib on voxnexus-openasr" >&2
  readelf -d "${BUILD_DIR}/voxnexus-openasr" >&2
  exit 1
fi
if readelf -l "${BUILD_DIR}/voxnexus-openasr" | grep -A1 "GNU_STACK" | grep "RWE" >/dev/null; then
  echo "[build-linux-package] ERROR: Executable stack (RWE) detected on voxnexus-openasr" >&2
  exit 1
fi

mkdir -p \
  "${STAGE_DIR}/bin" \
  "${STAGE_DIR}/lib" \
  "${STAGE_DIR}/share/voxnexus-openasr/vad" \
  "${STAGE_DIR}/share/voxnexus-openasr/samples" \
  "${STAGE_DIR}/share/voxnexus-openasr/licenses"

cp "${BUILD_DIR}/voxnexus-openasr" "${STAGE_DIR}/bin/voxnexus-openasr"
chmod 0755 "${STAGE_DIR}/bin/voxnexus-openasr"

cp "${SDK_DIR}/lib/libMNN.so" "${STAGE_DIR}/lib/libMNN.so"
cp "${SDK_DIR}/lib/libsherpa-mnn-c-api.so" "${STAGE_DIR}/lib/libsherpa-mnn-c-api.so"
chmod 0755 "${STAGE_DIR}/lib/libMNN.so" "${STAGE_DIR}/lib/libsherpa-mnn-c-api.so"

RES_SRC="${REPO_ROOT}/macos/VoxNexusOpenASR/Resources"
cp "${SDK_DIR}/silero_vad.mnn" "${STAGE_DIR}/share/voxnexus-openasr/vad/silero_vad.mnn"
cp "${RES_SRC}/sample_zh_16k.wav" "${STAGE_DIR}/share/voxnexus-openasr/samples/sample_zh_16k.wav"
cp "${RES_SRC}/sample_en_16k.wav" "${STAGE_DIR}/share/voxnexus-openasr/samples/sample_en_16k.wav"
cp "${RES_SRC}/MODEL_LICENSE_DEFAULT.txt" "${STAGE_DIR}/share/voxnexus-openasr/licenses/"
cp "${RES_SRC}/MODEL_NOTICE_ZH.txt" "${STAGE_DIR}/share/voxnexus-openasr/licenses/"
cp "${RES_SRC}/MODEL_NOTICE_EN.txt" "${STAGE_DIR}/share/voxnexus-openasr/licenses/"
cp "${RES_SRC}/THIRD_PARTY_NOTICES.txt" "${STAGE_DIR}/share/voxnexus-openasr/licenses/"
cp "${RES_SRC}/LICENSE_SILERO_VAD.txt" "${STAGE_DIR}/share/voxnexus-openasr/licenses/"
cp "${RES_SRC}/voxnexus-logo-dark.png" "${STAGE_DIR}/share/voxnexus-openasr/voxnexus-logo-dark.png"

cp "${REPO_ROOT}/LICENSE" "${STAGE_DIR}/LICENSE"
cp "${REPO_ROOT}/NOTICE" "${STAGE_DIR}/NOTICE"
cp "${LINUX_ROOT}/README.md" "${STAGE_DIR}/README.md"

cat > "${STAGE_DIR}/voxnexus-openasr.desktop" << 'EOF'
[Desktop Entry]
Type=Application
Version=1.0
Name=VoxNexus OpenASR
GenericName=On-Device Speech Recognition
Comment=100% On-Device Streaming and Offline ASR powered by VoxNexus-sherpa-mnn
Exec=voxnexus-openasr
Icon=voxnexus-logo-dark
Terminal=false
Categories=AudioVideo;Audio;Utility;
StartupNotify=true
EOF

# Strictly verify zero bundled ASR weights (only silero_vad.mnn is allowed)
UNEXPECTED_MNN="$(find "${STAGE_DIR}" -name '*.mnn' ! -name 'silero_vad.mnn')"
if [[ -n "${UNEXPECTED_MNN}" ]]; then
  echo "[build-linux-package] ERROR: Unexpected bundled ASR .mnn weights found:" >&2
  echo "${UNEXPECTED_MNN}" >&2
  exit 1
fi

OUT_TAR="${OUTPUT_DIR}/${PKG_NAME}.tar.gz"
tar --owner=0 --group=0 -C "${STAGE_PARENT}" -czf "${OUT_TAR}" "${PKG_NAME}"

(
  cd "${OUTPUT_DIR}"
  sha256sum "${PKG_NAME}.tar.gz" > "${PKG_NAME}.tar.gz.sha256"
)

echo "[build-linux-package] Packaged ${OUT_TAR}"
cat "${OUTPUT_DIR}/${PKG_NAME}.tar.gz.sha256"
