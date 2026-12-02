#!/usr/bin/env bash
# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Auto-detects host OS and CPU architecture (linux-x64, linux-arm64,
# macos-arm64, macos-x64), fetches and SHA-256-verifies the official
# VoxNexus-sherpa-mnn v0.1.0 prebuilt runtime archive into web/runtime/<plat>/,
# and stages bundled MIT Silero VAD + built-in 4.0s verification WAV clips.
#
# Environment overrides:
#   LOCAL_RELEASE_DIR           Optional directory containing local release archives
#   VOXNEXUS_SHERPA_MNN_VERSION Release tag (default: v0.1.0)
#   VOXNEXUS_RELEASE_BASE_URL   Base URL when LOCAL_RELEASE_DIR is unset
#   VOXNEXUS_PLATFORM           Optional platform override (e.g., linux-x64)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WEB_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
REPO_ROOT="$(cd "${WEB_ROOT}/.." && pwd)"

VERSION="${VOXNEXUS_SHERPA_MNN_VERSION:-v0.1.0}"
BASE_URL="${VOXNEXUS_RELEASE_BASE_URL:-https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn/releases/download/${VERSION}}"
RUNTIME_ROOT="${WEB_ROOT}/runtime"
ASSETS_OUT="${RUNTIME_ROOT}/assets"

detect_platform() {
  if [[ -n "${VOXNEXUS_PLATFORM:-}" ]]; then
    echo "${VOXNEXUS_PLATFORM}"
    return
  fi
  local os_name arch_name
  os_name="$(uname -s)"
  arch_name="$(uname -m)"
  case "${os_name}" in
    Linux)
      case "${arch_name}" in
        x86_64|amd64) echo "linux-x64" ;;
        aarch64|arm64) echo "linux-arm64" ;;
        *)
          echo "[fetch-prebuilt-sdk] ERROR: Unsupported Linux architecture: ${arch_name}" >&2
          exit 1
          ;;
      esac
      ;;
    Darwin)
      case "${arch_name}" in
        arm64|aarch64) echo "macos-arm64" ;;
        x86_64) echo "macos-x64" ;;
        *)
          echo "[fetch-prebuilt-sdk] ERROR: Unsupported macOS architecture: ${arch_name}" >&2
          exit 1
          ;;
      esac
      ;;
    *)
      echo "[fetch-prebuilt-sdk] ERROR: Unsupported OS: ${os_name}" >&2
      exit 1
      ;;
  esac
}

expected_sha256_for() {
  local artifact="$1"
  case "${artifact}" in
    VoxNexus-sherpa-mnn-v0.1.0-linux-x64.tar.gz)
      echo "7bd45dc5b891d9d2a6b02f5c53b75f1cd1ee3ca1d339eada5102e92b43b65eca"
      ;;
    VoxNexus-sherpa-mnn-v0.1.0-linux-arm64.tar.gz)
      echo "61747e2e771f19a44e58c4aa61512e641175788afe44df433fd106d9a534a570"
      ;;
    VoxNexus-sherpa-mnn-v0.1.0-macos-arm64.tar.gz)
      echo "d2b132e447e3db0b4bdd1241ca8170ccdc38c1d3b7b00767e9f2d60bba81c719"
      ;;
    VoxNexus-sherpa-mnn-v0.1.0-macos-x64.tar.gz)
      echo "3a7e83b3788c4032483545c3adaec426a8a20ae0574411ba0be37e2daa27ba7f"
      ;;
    silero_vad.mnn)
      echo "2e27263da684909d132e75cb6b8a93fd312467c1e0609c7a61468b1fef13155b"
      ;;
    *)
      echo ""
      ;;
  esac
}

compute_sha256() {
  local file="$1"
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "${file}" | awk '{print $1}'
  elif command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "${file}" | awk '{print $1}'
  else
    python3 -c 'import hashlib, sys; print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())' "${file}"
  fi
}

clean_path() {
  local target="$1"
  if [[ -e "${target}" ]]; then
    find "${target}" -delete
  fi
}

verify_sha256_if_known() {
  local file="$1"
  local artifact_name="$2"
  if [[ "${VERSION}" != "v0.1.0" && "${artifact_name}" != "silero_vad.mnn" ]]; then
    return 0
  fi
  local expected actual
  expected="$(expected_sha256_for "${artifact_name}")"
  if [[ -z "${expected}" ]]; then
    return 0
  fi
  actual="$(compute_sha256 "${file}")"
  if [[ "${actual}" != "${expected}" ]]; then
    echo "[fetch-prebuilt-sdk] ERROR: SHA-256 mismatch for ${artifact_name}" >&2
    echo "  Expected: ${expected}" >&2
    echo "  Actual:   ${actual}" >&2
    exit 1
  fi
  echo "[fetch-prebuilt-sdk] Verified SHA-256 for ${artifact_name}: ${actual}"
}

PLAT="$(detect_platform)"
PLAT_DIR="${RUNTIME_ROOT}/${PLAT}"
TARBALL="VoxNexus-sherpa-mnn-${VERSION}-${PLAT}.tar.gz"
STAGING_DIR="${RUNTIME_ROOT}/.staging-${PLAT}"

if [[ "${PLAT}" == macos-* ]]; then
  LIB_EXT="dylib"
else
  LIB_EXT="so"
fi

if [[ -f "${PLAT_DIR}/lib/libsherpa-mnn-c-api.${LIB_EXT}" \
   && -f "${PLAT_DIR}/lib/libMNN.${LIB_EXT}" \
   && "${FORCE_REFETCH_SDK:-0}" != "1" ]]; then
  echo "[fetch-prebuilt-sdk] Runtime already staged at ${PLAT_DIR}"
else
  clean_path "${STAGING_DIR}"
  mkdir -p "${STAGING_DIR}"
  ARCHIVE_PATH="${STAGING_DIR}/${TARBALL}"

  if [[ -n "${LOCAL_RELEASE_DIR:-}" && -f "${LOCAL_RELEASE_DIR}/${TARBALL}" ]]; then
    echo "[fetch-prebuilt-sdk] Using local release archive: ${LOCAL_RELEASE_DIR}/${TARBALL}"
    cp "${LOCAL_RELEASE_DIR}/${TARBALL}" "${ARCHIVE_PATH}"
  else
    URL="${BASE_URL}/${TARBALL}"
    echo "[fetch-prebuilt-sdk] Downloading ${URL} ..."
    curl -fL --retry 3 -o "${ARCHIVE_PATH}" "${URL}"
  fi

  verify_sha256_if_known "${ARCHIVE_PATH}" "${TARBALL}"

  mkdir -p "${STAGING_DIR}/extracted"
  tar -xzf "${ARCHIVE_PATH}" -C "${STAGING_DIR}/extracted"
  EXTRACTED_ROOT="$(find "${STAGING_DIR}/extracted" -mindepth 1 -maxdepth 1 -type d | head -n 1)"

  clean_path "${PLAT_DIR}"
  mkdir -p "${RUNTIME_ROOT}"
  mv "${EXTRACTED_ROOT}" "${PLAT_DIR}"
  clean_path "${STAGING_DIR}"
  echo "[fetch-prebuilt-sdk] Staged native C API SDK at ${PLAT_DIR}"
fi

mkdir -p "${ASSETS_OUT}"

# Stage MIT Silero VAD (.mnn)
VAD_DEST="${ASSETS_OUT}/silero_vad.mnn"
if [[ ! -f "${VAD_DEST}" || "${FORCE_REFETCH_SDK:-0}" == "1" ]]; then
  if [[ -f "${REPO_ROOT}/macos/VoxNexusOpenASR/Resources/silero_vad.mnn" ]]; then
    cp "${REPO_ROOT}/macos/VoxNexusOpenASR/Resources/silero_vad.mnn" "${VAD_DEST}"
  elif [[ -f "${REPO_ROOT}/ios/VoxNexusOpenASR/Resources/silero_vad.mnn" ]]; then
    cp "${REPO_ROOT}/ios/VoxNexusOpenASR/Resources/silero_vad.mnn" "${VAD_DEST}"
  elif [[ -f "${REPO_ROOT}/android/app/src/main/assets/vad/silero_vad.mnn" ]]; then
    cp "${REPO_ROOT}/android/app/src/main/assets/vad/silero_vad.mnn" "${VAD_DEST}"
  elif [[ -n "${LOCAL_RELEASE_DIR:-}" && -f "${LOCAL_RELEASE_DIR}/silero_vad.mnn" ]]; then
    cp "${LOCAL_RELEASE_DIR}/silero_vad.mnn" "${VAD_DEST}"
  else
    VAD_URL="${SILERO_VAD_MNN_URL:-${BASE_URL}/silero_vad.mnn}"
    echo "[fetch-prebuilt-sdk] Downloading ${VAD_URL} ..."
    curl -fL --retry 3 -o "${VAD_DEST}" "${VAD_URL}"
  fi
  verify_sha256_if_known "${VAD_DEST}" "silero_vad.mnn"
fi

# Stage built-in 4.0s 16 kHz Chinese & English verification samples + companion templates if in repo
for sample_name in sample_zh_16k.wav sample_en_16k.wav; do
  if [[ ! -f "${ASSETS_OUT}/${sample_name}" ]]; then
    if [[ -f "${REPO_ROOT}/macos/VoxNexusOpenASR/Resources/${sample_name}" ]]; then
      cp "${REPO_ROOT}/macos/VoxNexusOpenASR/Resources/${sample_name}" "${ASSETS_OUT}/${sample_name}"
    elif [[ -f "${REPO_ROOT}/ios/VoxNexusOpenASR/Resources/${sample_name}" ]]; then
      cp "${REPO_ROOT}/ios/VoxNexusOpenASR/Resources/${sample_name}" "${ASSETS_OUT}/${sample_name}"
    elif [[ -f "${REPO_ROOT}/android/app/src/main/assets/samples/${sample_name}" ]]; then
      cp "${REPO_ROOT}/android/app/src/main/assets/samples/${sample_name}" "${ASSETS_OUT}/${sample_name}"
    fi
  fi
done

for tpl_name in MODEL_LICENSE_DEFAULT.txt MODEL_NOTICE_ZH.txt MODEL_NOTICE_EN.txt; do
  if [[ ! -f "${ASSETS_OUT}/${tpl_name}" && -f "${REPO_ROOT}/macos/VoxNexusOpenASR/Resources/${tpl_name}" ]]; then
    cp "${REPO_ROOT}/macos/VoxNexusOpenASR/Resources/${tpl_name}" "${ASSETS_OUT}/${tpl_name}"
  fi
done

for logo_name in voxnexus-logo-dark.svg voxnexus-logo-light.svg; do
  if [[ ! -f "${ASSETS_OUT}/${logo_name}" && -f "${REPO_ROOT}/assets/${logo_name}" ]]; then
    cp "${REPO_ROOT}/assets/${logo_name}" "${ASSETS_OUT}/${logo_name}"
  fi
done

echo "[fetch-prebuilt-sdk] Ready (${PLAT}):"
echo "  C API Library: ${PLAT_DIR}/lib/libsherpa-mnn-c-api.${LIB_EXT}"
echo "  Silero VAD:    ${VAD_DEST}"
