#!/usr/bin/env bash
# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Fetches and verifies the official VoxNexus-sherpa-mnn v0.1.0 iOS XCFramework
# (ios-arm64 device + ios-arm64_x86_64-simulator), injects a Clang
# module.modulemap, and stages ios/third_party/VoxNexusSherpaMnn.xcframework.
#
# Environment overrides:
#   LOCAL_RELEASE_DIR           Optional local directory containing release .tar.gz files
#   VOXNEXUS_SHERPA_MNN_VERSION Release tag (default: v0.1.0)
#   VOXNEXUS_RELEASE_BASE_URL   Base download URL when LOCAL_RELEASE_DIR is unset

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IOS_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
VERSION="${VOXNEXUS_SHERPA_MNN_VERSION:-v0.1.0}"
BASE_URL="${VOXNEXUS_RELEASE_BASE_URL:-https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn/releases/download/${VERSION}}"
THIRD_PARTY_DIR="${IOS_ROOT}/third_party"
XCFRAMEWORK_OUT="${THIRD_PARTY_DIR}/VoxNexusSherpaMnn.xcframework"
WORK_DIR="${THIRD_PARTY_DIR}/.staging"

if [[ -z "${DEVELOPER_DIR:-}" && -d "/Applications/Xcode.app/Contents/Developer" ]]; then
  export DEVELOPER_DIR="/Applications/Xcode.app/Contents/Developer"
fi

SHA_IOS_XCF="81edcc719ffe1af4fdde7a8a74188b060c54b18e4489d51d3efdf0bf6e31c2bc"

if [[ -f "${XCFRAMEWORK_OUT}/Info.plist" \
   && -f "${XCFRAMEWORK_OUT}/ios-arm64/libVoxNexusSherpaMnn.a" \
   && -f "${XCFRAMEWORK_OUT}/ios-arm64_x86_64-simulator/libVoxNexusSherpaMnn.a" \
   && -f "${XCFRAMEWORK_OUT}/ios-arm64/Headers/module.modulemap" \
   && "${FORCE_REBUILD_XCFRAMEWORK:-0}" != "1" ]]; then
  echo "[fetch-prebuilt-sdk] iOS VoxNexusSherpaMnn.xcframework already staged at ${XCFRAMEWORK_OUT}"
  exit 0
fi

clean_path() {
  local target="$1"
  if [[ -e "${target}" ]]; then
    find "${target}" -delete
  fi
}

clean_path "${WORK_DIR}"
mkdir -p "${WORK_DIR}/archives" "${WORK_DIR}/extracted" "${WORK_DIR}/headers"

FILENAME="VoxNexus-sherpa-mnn-${VERSION}-ios-xcframework.tar.gz"
TAR_IOS="${WORK_DIR}/archives/${FILENAME}"

if [[ -n "${LOCAL_RELEASE_DIR:-}" && -f "${LOCAL_RELEASE_DIR}/${FILENAME}" ]]; then
  echo "[fetch-prebuilt-sdk] Using local release archive: ${LOCAL_RELEASE_DIR}/${FILENAME}"
  cp "${LOCAL_RELEASE_DIR}/${FILENAME}" "${TAR_IOS}"
else
  URL="${BASE_URL}/${FILENAME}"
  echo "[fetch-prebuilt-sdk] Downloading ${URL} ..."
  curl -fL --retry 3 -o "${TAR_IOS}" "${URL}"
fi

if [[ "${VERSION}" == "v0.1.0" ]]; then
  ACTUAL_SHA="$(shasum -a 256 "${TAR_IOS}" | awk '{print $1}')"
  if [[ "${ACTUAL_SHA}" != "${SHA_IOS_XCF}" ]]; then
    echo "[fetch-prebuilt-sdk] ERROR: SHA-256 mismatch for ${FILENAME}" >&2
    echo "  Expected: ${SHA_IOS_XCF}" >&2
    echo "  Actual:   ${ACTUAL_SHA}" >&2
    exit 1
  fi
  echo "[fetch-prebuilt-sdk] Verified SHA-256 for ${FILENAME}: ${ACTUAL_SHA}"
fi

tar -xzf "${TAR_IOS}" -C "${WORK_DIR}/extracted"
EXTRACTED_TOP="$(find "${WORK_DIR}/extracted" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
SRC_XCF="${EXTRACTED_TOP}/VoxNexusSherpaMnn.xcframework"

cp -R "${SRC_XCF}/ios-arm64/Headers/MNN" "${WORK_DIR}/headers/"
cp -R "${SRC_XCF}/ios-arm64/Headers/sherpa-mnn" "${WORK_DIR}/headers/"

cat > "${WORK_DIR}/headers/module.modulemap" << 'EOF'
module VoxNexusSherpaMnn {
  header "sherpa-mnn/c-api/c-api.h"
  export *
  link "c++"
}
EOF

clean_path "${XCFRAMEWORK_OUT}"
mkdir -p "${THIRD_PARTY_DIR}"

echo "[fetch-prebuilt-sdk] Assembling iOS VoxNexusSherpaMnn.xcframework with module.modulemap ..."
xcodebuild -create-xcframework \
  -library "${SRC_XCF}/ios-arm64/libVoxNexusSherpaMnn.a" \
  -headers "${WORK_DIR}/headers" \
  -library "${SRC_XCF}/ios-arm64_x86_64-simulator/libVoxNexusSherpaMnn.a" \
  -headers "${WORK_DIR}/headers" \
  -output "${XCFRAMEWORK_OUT}"

clean_path "${WORK_DIR}"

echo "[fetch-prebuilt-sdk] Staged iOS XCFramework at: ${XCFRAMEWORK_OUT}"
xcrun lipo -info \
  "${XCFRAMEWORK_OUT}/ios-arm64/libVoxNexusSherpaMnn.a" \
  "${XCFRAMEWORK_OUT}/ios-arm64_x86_64-simulator/libVoxNexusSherpaMnn.a"
