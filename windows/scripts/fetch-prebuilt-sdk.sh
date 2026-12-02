#!/usr/bin/env bash
# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Fetches and SHA-256-verifies the official VoxNexus-sherpa-mnn v0.1.0
# Windows x86_64 SDK into windows/third_party/windows-x64/.
#
# Environment variables:
#   LOCAL_RELEASE_DIR           Optional local directory containing release tarballs
#   VOXNEXUS_SHERPA_MNN_VERSION Release tag (default: v0.1.0)
#   VOXNEXUS_RELEASE_BASE_URL   Base download URL when LOCAL_RELEASE_DIR is unset

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WIN_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
VERSION="${VOXNEXUS_SHERPA_MNN_VERSION:-v0.1.0}"
BASE_URL="${VOXNEXUS_RELEASE_BASE_URL:-https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn/releases/download/${VERSION}}"

EXPECTED_SHA="ec23b527910716016d60aebc2dd7958a5f3dd7514503a295418d5cfd839a6deb"
EXPECTED_VAD_SHA="2e27263da684909d132e75cb6b8a93fd312467c1e0609c7a61468b1fef13155b"
ARCHIVE_NAME="VoxNexus-sherpa-mnn-${VERSION}-windows-x64.tar.gz"
DEST_DIR="${WIN_ROOT}/third_party/windows-x64"
WORK_DIR="${WIN_ROOT}/third_party/.staging-win64"

compute_sha256() {
  local f="$1"
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "${f}" | awk '{print $1}'
  else
    shasum -a 256 "${f}" | awk '{print $1}'
  fi
}

clean_tree() {
  local p="$1"
  if [[ -e "${p}" ]]; then
    find "${p}" -delete
  fi
}

if [[ -f "${DEST_DIR}/include/sherpa-mnn/c-api/c-api.h" \
   && -f "${DEST_DIR}/lib/libsherpa-mnn-c-api.dll.a" \
   && -f "${DEST_DIR}/bin/libsherpa-mnn-c-api.dll" \
   && -f "${DEST_DIR}/bin/libMNN.dll" \
   && "${FORCE_REFETCH:-0}" != "1" ]]; then
  echo "[fetch-prebuilt-sdk] Windows x64 SDK already staged at ${DEST_DIR}"
  exit 0
fi

clean_tree "${WORK_DIR}"
mkdir -p "${WORK_DIR}"

TAR_PATH="${WORK_DIR}/${ARCHIVE_NAME}"
if [[ -n "${LOCAL_RELEASE_DIR:-}" && -f "${LOCAL_RELEASE_DIR}/${ARCHIVE_NAME}" ]]; then
  echo "[fetch-prebuilt-sdk] Copying local archive ${LOCAL_RELEASE_DIR}/${ARCHIVE_NAME}"
  cp "${LOCAL_RELEASE_DIR}/${ARCHIVE_NAME}" "${TAR_PATH}"
else
  echo "[fetch-prebuilt-sdk] Downloading ${BASE_URL}/${ARCHIVE_NAME} ..."
  curl -fL --retry 3 -o "${TAR_PATH}" "${BASE_URL}/${ARCHIVE_NAME}"
fi

if [[ "${VERSION}" == "v0.1.0" ]]; then
  ACTUAL_SHA="$(compute_sha256 "${TAR_PATH}")"
  if [[ "${ACTUAL_SHA}" != "${EXPECTED_SHA}" ]]; then
    echo "[fetch-prebuilt-sdk] ERROR: SHA-256 mismatch for ${ARCHIVE_NAME}" >&2
    echo "  Expected: ${EXPECTED_SHA}" >&2
    echo "  Actual:   ${ACTUAL_SHA}" >&2
    exit 1
  fi
  echo "[fetch-prebuilt-sdk] Verified SHA-256: ${ACTUAL_SHA}"
fi

mkdir -p "${WORK_DIR}/extracted"
tar -xzf "${TAR_PATH}" -C "${WORK_DIR}/extracted"
EXTRACTED_ROOT="$(find "${WORK_DIR}/extracted" -mindepth 1 -maxdepth 1 -type d | head -n 1)"

clean_tree "${DEST_DIR}"
mkdir -p "${DEST_DIR}"
cp -R "${EXTRACTED_ROOT}/"* "${DEST_DIR}/"

VAD_FALLBACK="${WIN_ROOT}/../macos/VoxNexusOpenASR/Resources/silero_vad.mnn"
if [[ -f "${VAD_FALLBACK}" ]]; then
  cp "${VAD_FALLBACK}" "${DEST_DIR}/silero_vad.mnn"
elif [[ -n "${LOCAL_RELEASE_DIR:-}" && -f "${LOCAL_RELEASE_DIR}/silero_vad.mnn" ]]; then
  cp "${LOCAL_RELEASE_DIR}/silero_vad.mnn" "${DEST_DIR}/silero_vad.mnn"
else
  curl -fL --retry 3 -o "${DEST_DIR}/silero_vad.mnn" "${BASE_URL}/silero_vad.mnn"
fi

if [[ "${VERSION}" == "v0.1.0" ]]; then
  VAD_SHA="$(compute_sha256 "${DEST_DIR}/silero_vad.mnn")"
  if [[ "${VAD_SHA}" != "${EXPECTED_VAD_SHA}" ]]; then
    echo "[fetch-prebuilt-sdk] ERROR: silero_vad.mnn SHA-256 mismatch (${VAD_SHA})" >&2
    exit 1
  fi
fi

clean_tree "${WORK_DIR}"
echo "[fetch-prebuilt-sdk] Staged Windows-x64 SDK at ${DEST_DIR}"
