#!/usr/bin/env bash
# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Fetches and verifies the official VoxNexus-sherpa-mnn v0.1.0 macOS SDKs
# (macos-arm64 and macos-x64), merges static archives into a universal binary
# (arm64 + x86_64), injects a Clang module.modulemap, and stages
# macos/third_party/VoxNexusSherpaMnn.xcframework.
#
# Environment overrides:
#   LOCAL_RELEASE_DIR           Optional local directory containing release .tar.gz files
#   VOXNEXUS_SHERPA_MNN_VERSION Release tag (default: v0.1.0)
#   VOXNEXUS_RELEASE_BASE_URL   Base download URL when LOCAL_RELEASE_DIR is unset

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MACOS_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
VERSION="${VOXNEXUS_SHERPA_MNN_VERSION:-v0.1.0}"
BASE_URL="${VOXNEXUS_RELEASE_BASE_URL:-https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn/releases/download/${VERSION}}"
THIRD_PARTY_DIR="${MACOS_ROOT}/third_party"
XCFRAMEWORK_OUT="${THIRD_PARTY_DIR}/VoxNexusSherpaMnn.xcframework"
WORK_DIR="${THIRD_PARTY_DIR}/.staging"

if [[ -z "${DEVELOPER_DIR:-}" && -d "/Applications/Xcode.app/Contents/Developer" ]]; then
  export DEVELOPER_DIR="/Applications/Xcode.app/Contents/Developer"
fi

SHA_MAC_ARM64="d2b132e447e3db0b4bdd1241ca8170ccdc38c1d3b7b00767e9f2d60bba81c719"
SHA_MAC_X64="3a7e83b3788c4032483545c3adaec426a8a20ae0574411ba0be37e2daa27ba7f"

if [[ -f "${XCFRAMEWORK_OUT}/Info.plist" \
   && -f "${XCFRAMEWORK_OUT}/macos-arm64_x86_64/libVoxNexusSherpaMnn.a" \
   && -f "${XCFRAMEWORK_OUT}/macos-arm64_x86_64/Headers/module.modulemap" \
   && "${FORCE_REBUILD_XCFRAMEWORK:-0}" != "1" ]]; then
  echo "[fetch-prebuilt-sdk] macOS VoxNexusSherpaMnn.xcframework already staged at ${XCFRAMEWORK_OUT}"
  exit 0
fi

clean_path() {
  local target="$1"
  if [[ -e "${target}" ]]; then
    find "${target}" -delete
  fi
}

fetch_and_verify() {
  local filename="$1"
  local expected_sha="$2"
  local dest_file="$3"

  if [[ -n "${LOCAL_RELEASE_DIR:-}" && -f "${LOCAL_RELEASE_DIR}/${filename}" ]]; then
    echo "[fetch-prebuilt-sdk] Using local release archive: ${LOCAL_RELEASE_DIR}/${filename}"
    cp "${LOCAL_RELEASE_DIR}/${filename}" "${dest_file}"
  else
    local url="${BASE_URL}/${filename}"
    echo "[fetch-prebuilt-sdk] Downloading ${url} ..."
    curl -fL --retry 3 -o "${dest_file}" "${url}"
  fi

  if [[ "${VERSION}" == "v0.1.0" ]]; then
    local actual_sha
    actual_sha="$(shasum -a 256 "${dest_file}" | awk '{print $1}')"
    if [[ "${actual_sha}" != "${expected_sha}" ]]; then
      echo "[fetch-prebuilt-sdk] ERROR: SHA-256 mismatch for ${filename}" >&2
      echo "  Expected: ${expected_sha}" >&2
      echo "  Actual:   ${actual_sha}" >&2
      exit 1
    fi
    echo "[fetch-prebuilt-sdk] Verified SHA-256 for ${filename}: ${actual_sha}"
  fi
}

clean_path "${WORK_DIR}"
mkdir -p "${WORK_DIR}/archives" "${WORK_DIR}/extracted/arm64" "${WORK_DIR}/extracted/x64" "${WORK_DIR}/merged" "${WORK_DIR}/headers"

TAR_ARM="${WORK_DIR}/archives/VoxNexus-sherpa-mnn-${VERSION}-macos-arm64.tar.gz"
TAR_X64="${WORK_DIR}/archives/VoxNexus-sherpa-mnn-${VERSION}-macos-x64.tar.gz"

fetch_and_verify "VoxNexus-sherpa-mnn-${VERSION}-macos-arm64.tar.gz" "${SHA_MAC_ARM64}" "${TAR_ARM}"
fetch_and_verify "VoxNexus-sherpa-mnn-${VERSION}-macos-x64.tar.gz" "${SHA_MAC_X64}" "${TAR_X64}"

tar -xzf "${TAR_ARM}" -C "${WORK_DIR}/extracted/arm64"
tar -xzf "${TAR_X64}" -C "${WORK_DIR}/extracted/x64"

MAC_ARM_ROOT="$(find "${WORK_DIR}/extracted/arm64" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
MAC_X64_ROOT="$(find "${WORK_DIR}/extracted/x64" -mindepth 1 -maxdepth 1 -type d | head -n 1)"

echo "[fetch-prebuilt-sdk] Merging macOS arm64 & x86_64 static libraries ..."
xcrun libtool -static -no_warning_for_no_symbols \
  -o "${WORK_DIR}/merged/libVoxNexusSherpaMnn-arm64.a" \
  "${MAC_ARM_ROOT}/lib/"*.a

xcrun libtool -static -no_warning_for_no_symbols \
  -o "${WORK_DIR}/merged/libVoxNexusSherpaMnn-x64.a" \
  "${MAC_X64_ROOT}/lib/"*.a

mkdir -p "${WORK_DIR}/merged/macos-arm64_x86_64"
xcrun lipo -create \
  "${WORK_DIR}/merged/libVoxNexusSherpaMnn-arm64.a" \
  "${WORK_DIR}/merged/libVoxNexusSherpaMnn-x64.a" \
  -output "${WORK_DIR}/merged/macos-arm64_x86_64/libVoxNexusSherpaMnn.a"

cp -R "${MAC_ARM_ROOT}/include/MNN" "${WORK_DIR}/headers/"
cp -R "${MAC_ARM_ROOT}/include/sherpa-mnn" "${WORK_DIR}/headers/"

cat > "${WORK_DIR}/headers/module.modulemap" << 'EOF'
module VoxNexusSherpaMnn {
  header "sherpa-mnn/c-api/c-api.h"
  export *
  link "c++"
}
EOF

clean_path "${XCFRAMEWORK_OUT}"
mkdir -p "${THIRD_PARTY_DIR}"

echo "[fetch-prebuilt-sdk] Assembling macOS universal VoxNexusSherpaMnn.xcframework ..."
xcodebuild -create-xcframework \
  -library "${WORK_DIR}/merged/macos-arm64_x86_64/libVoxNexusSherpaMnn.a" \
  -headers "${WORK_DIR}/headers" \
  -output "${XCFRAMEWORK_OUT}"

clean_path "${WORK_DIR}"

echo "[fetch-prebuilt-sdk] Staged macOS universal XCFramework at: ${XCFRAMEWORK_OUT}"
xcrun lipo -info "${XCFRAMEWORK_OUT}/macos-arm64_x86_64/libVoxNexusSherpaMnn.a"
