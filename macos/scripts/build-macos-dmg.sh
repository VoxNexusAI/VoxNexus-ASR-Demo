#!/usr/bin/env bash
# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Builds Universal (arm64 + x86_64) Release VoxNexusOpenASR.app for macOS 13.0+
# and packages VoxNexus-OpenASR-<version>-macos-universal.dmg (+ .sha256).
#
# Environment overrides:
#   OUT_DIR                     Output directory (default: macos/build/release)
#   VOXNEXUS_OPENASR_VERSION    Version tag (default: v0.1.0)
#   LOCAL_RELEASE_DIR           Optional local SDK release tarball directory
#   DEVELOPER_ID_APP            Optional "Developer ID Application: ..." signing identity
#   NOTARY_KEYCHAIN_PROFILE     Optional notarytool keychain profile for Apple notarization

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MACOS_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
VERSION="${VOXNEXUS_OPENASR_VERSION:-v0.1.0}"
OUT_DIR="${OUT_DIR:-${MACOS_ROOT}/build/release}"
WORK_DIR="${MACOS_ROOT}/build/dmg-work"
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
mkdir -p "${DERIVED_DIR}" "${STAGE_DIR}" "${OUT_DIR}"
OUT_DIR_ABS="$(cd "${OUT_DIR}" && pwd)"

echo "[build-macos-dmg] Building Universal (arm64 + x86_64) VoxNexusOpenASR.app ..."
xcodebuild \
  -project "${MACOS_ROOT}/VoxNexusOpenASR.xcodeproj" \
  -scheme VoxNexusOpenASR \
  -sdk macosx \
  -configuration Release \
  -derivedDataPath "${DERIVED_DIR}" \
  ARCHS="arm64 x86_64" \
  ONLY_ACTIVE_ARCH=NO \
  CODE_SIGN_IDENTITY="-" \
  CODE_SIGN_STYLE=Manual \
  build

BUILT_APP="${DERIVED_DIR}/Build/Products/Release/VoxNexusOpenASR.app"
if [[ ! -d "${BUILT_APP}" ]]; then
  echo "[build-macos-dmg] ERROR: Expected app bundle not found at ${BUILT_APP}" >&2
  exit 1
fi

# Verify zero ASR weights are bundled inside Contents/Resources
for weight_file in encoder.mnn decoder.mnn joiner.mnn; do
  if [[ -e "${BUILT_APP}/Contents/Resources/${weight_file}" ]]; then
    echo "[build-macos-dmg] ERROR: Unexpected bundled ASR weight ${weight_file}" >&2
    exit 1
  fi
done

LIPO_OUT="$(xcrun lipo -info "${BUILT_APP}/Contents/MacOS/VoxNexusOpenASR")"
echo "[build-macos-dmg] Binary architectures: ${LIPO_OUT}"
if [[ "${LIPO_OUT}" != *"arm64"* || "${LIPO_OUT}" != *"x86_64"* ]]; then
  echo "[build-macos-dmg] ERROR: Binary is not universal (arm64 + x86_64)!" >&2
  exit 1
fi

cp -R "${BUILT_APP}" "${STAGE_DIR}/VoxNexusOpenASR.app"

if [[ -n "${DEVELOPER_ID_APP:-}" ]]; then
  echo "[build-macos-dmg] Signing with Developer ID identity: ${DEVELOPER_ID_APP}"
  codesign --force --deep --options runtime \
    --entitlements "${MACOS_ROOT}/Config/VoxNexusOpenASR-Direct.entitlements" \
    --sign "${DEVELOPER_ID_APP}" \
    "${STAGE_DIR}/VoxNexusOpenASR.app"
else
  codesign --force --deep \
    --entitlements "${MACOS_ROOT}/Config/VoxNexusOpenASR-Direct.entitlements" \
    --sign - \
    "${STAGE_DIR}/VoxNexusOpenASR.app"
fi

ln -s /Applications "${STAGE_DIR}/Applications"

DMG_NAME="VoxNexus-OpenASR-${VERSION}-macos-universal.dmg"
DMG_PATH="${OUT_DIR_ABS}/${DMG_NAME}"
clean_path "${DMG_PATH}"
clean_path "${DMG_PATH}.sha256"

echo "[build-macos-dmg] Creating compressed UDZO disk image ..."
hdiutil create \
  -volname "VoxNexus OpenASR" \
  -srcfolder "${STAGE_DIR}" \
  -ov \
  -format UDZO \
  "${DMG_PATH}"

if [[ -n "${DEVELOPER_ID_APP:-}" ]]; then
  codesign --force --sign "${DEVELOPER_ID_APP}" "${DMG_PATH}"
  if [[ -n "${NOTARY_KEYCHAIN_PROFILE:-}" ]]; then
    echo "[build-macos-dmg] Submitting DMG for Apple notarization ..."
    xcrun notarytool submit "${DMG_PATH}" --keychain-profile "${NOTARY_KEYCHAIN_PROFILE}" --wait
    xcrun stapler staple "${DMG_PATH}"
  fi
fi

(
  cd "${OUT_DIR_ABS}"
  shasum -a 256 "${DMG_NAME}" > "${DMG_NAME}.sha256"
)

clean_path "${STAGE_DIR}"

echo "[build-macos-dmg] Packaged universal macOS DMG: ${DMG_PATH}"
cat "${DMG_PATH}.sha256"
