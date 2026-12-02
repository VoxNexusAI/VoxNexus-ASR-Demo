#!/usr/bin/env bash
# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Builds the universal arm64 iphoneos Release bundle for VoxNexus OpenASR and
# packages VoxNexus-OpenASR-<version>-ios-unsigned.ipa (+ .sha256) ready for
# TrollStore, AltStore, SideStore, Sideloadly, or enterprise/ad-hoc re-signing.
#
# Environment overrides:
#   OUT_DIR                     Output directory (default: ios/build/release)
#   VOXNEXUS_OPENASR_VERSION    Version tag (default: v0.1.0)
#   LOCAL_RELEASE_DIR           Optional local SDK release tarball directory

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IOS_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
VERSION="${VOXNEXUS_OPENASR_VERSION:-v0.1.0}"
OUT_DIR="${OUT_DIR:-${IOS_ROOT}/build/release}"
WORK_DIR="${IOS_ROOT}/build/ipa-work"
DERIVED_DIR="${WORK_DIR}/DerivedData"
STAGE_DIR="${WORK_DIR}/stage"

if [[ -z "${DEVELOPER_DIR:-}" && -d "/Applications/Xcode.app/Contents/Developer" ]]; then
  export DEVELOPER_DIR="/Applications/Xcode.app/Contents/Developer"
fi

clean_path() {
  local target="$1"
  if [[ -e "${target}" ]]; then
    find "${target}" -delete
  fi
}

"${SCRIPT_DIR}/fetch-prebuilt-sdk.sh"

clean_path "${STAGE_DIR}"
mkdir -p "${DERIVED_DIR}" "${STAGE_DIR}/Payload" "${OUT_DIR}"
OUT_DIR_ABS="$(cd "${OUT_DIR}" && pwd)"

echo "[build-unsigned-ipa] Building VoxNexusOpenASR (iphoneos arm64 Release) ..."
xcodebuild \
  -project "${IOS_ROOT}/VoxNexusOpenASR.xcodeproj" \
  -scheme VoxNexusOpenASR \
  -sdk iphoneos \
  -configuration Release \
  -derivedDataPath "${DERIVED_DIR}" \
  ARCHS=arm64 \
  ONLY_ACTIVE_ARCH=NO \
  CODE_SIGNING_ALLOWED=NO \
  CODE_SIGNING_REQUIRED=NO \
  CODE_SIGN_IDENTITY="" \
  build

BUILT_APP="${DERIVED_DIR}/Build/Products/Release-iphoneos/VoxNexusOpenASR.app"
if [[ ! -d "${BUILT_APP}" ]]; then
  echo "[build-unsigned-ipa] ERROR: Expected app bundle not found at ${BUILT_APP}" >&2
  exit 1
fi

# Verify zero ASR weights are bundled inside the app
for weight_file in encoder.mnn decoder.mnn joiner.mnn; do
  if [[ -e "${BUILT_APP}/${weight_file}" ]]; then
    echo "[build-unsigned-ipa] ERROR: Unexpected bundled ASR weight ${weight_file}" >&2
    exit 1
  fi
done

cp -R "${BUILT_APP}" "${STAGE_DIR}/Payload/VoxNexusOpenASR.app"

# Apply clean ad-hoc Mach-O signature (compatible with TrollStore and re-signers)
codesign --force --sign - --timestamp=none "${STAGE_DIR}/Payload/VoxNexusOpenASR.app"

IPA_NAME="VoxNexus-OpenASR-${VERSION}-ios-unsigned.ipa"
IPA_PATH="${OUT_DIR_ABS}/${IPA_NAME}"
clean_path "${IPA_PATH}"
clean_path "${IPA_PATH}.sha256"

(
  cd "${STAGE_DIR}"
  zip -qry "${IPA_PATH}" Payload
)

(
  cd "${OUT_DIR_ABS}"
  shasum -a 256 "${IPA_NAME}" > "${IPA_NAME}.sha256"
)

echo "[build-unsigned-ipa] Verify binary slice:"
xcrun lipo -info "${STAGE_DIR}/Payload/VoxNexusOpenASR.app/VoxNexusOpenASR"
clean_path "${STAGE_DIR}"

echo "[build-unsigned-ipa] Packaged unsigned IPA: ${IPA_PATH}"
cat "${IPA_PATH}.sha256"
