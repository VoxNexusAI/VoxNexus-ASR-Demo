#!/usr/bin/env bash
# Copyright 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Builds Universal (arm64-v8a 16 KB aligned + armeabi-v7a) Release APK for Android 7.0+ (API 24-35),
# verifies zero bundled ASR weights and 16 KB ELF PT_LOAD alignment, signs with APK Signature
# Scheme v2 + v3 when KEYSTORE_PATH is provided, and writes SHA-256 checksum.
#
# Environment overrides:
#   OUT_DIR                     Output directory (default: android/build/release)
#   VOXNEXUS_ANDROID_VERSION    Version tag (default: v0.1.0)
#   LOCAL_RELEASE_DIR           Optional local SDK release tarball directory
#   KEYSTORE_PATH               Optional .jks/.p12 keystore for V2+V3 release signing
#   KEYSTORE_ALIAS              Key alias (default: voxnexus-asr-release)
#   KEYSTORE_PASS_FILE          Path to file containing keystore/key password

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ANDROID_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
VERSION="${VOXNEXUS_ANDROID_VERSION:-v0.1.0}"
OUT_DIR="${OUT_DIR:-${ANDROID_ROOT}/build/release}"
SDK_ROOT="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"

if [[ -z "${SDK_ROOT}" || ! -d "${SDK_ROOT}" ]]; then
    for cand in "/opt/homebrew/share/android-commandlinetools" "${HOME}/Library/Android/sdk" "${HOME}/Android/Sdk"; do
        if [[ -d "${cand}" ]]; then
            SDK_ROOT="${cand}"
            break
        fi
    done
fi
if [[ -z "${SDK_ROOT}" || ! -d "${SDK_ROOT}" ]]; then
    echo "[build-android-apk] ERROR: ANDROID_HOME / Android SDK not found." >&2
    exit 1
fi
export ANDROID_HOME="${SDK_ROOT}"

BUILD_TOOLS_DIR="$(find "${SDK_ROOT}/build-tools" -mindepth 1 -maxdepth 1 -type d | sort -V | tail -n 1)"
ZIPALIGN="${BUILD_TOOLS_DIR}/zipalign"
APKSIGNER="${BUILD_TOOLS_DIR}/apksigner"

"${SCRIPT_DIR}/fetch-prebuilt-sdk.sh"

cd "${ANDROID_ROOT}"
./gradlew assembleRelease --no-daemon

UNSIGNED_APK="${ANDROID_ROOT}/app/build/outputs/apk/release/app-release-unsigned.apk"
if [[ ! -f "${UNSIGNED_APK}" ]]; then
    echo "[build-android-apk] ERROR: Expected unsigned APK not found at ${UNSIGNED_APK}" >&2
    exit 1
fi

# Verify zero ASR model weights are bundled in the APK
if unzip -l "${UNSIGNED_APK}" | grep -Eq "encoder\.mnn|decoder\.mnn|joiner\.mnn"; then
    echo "[build-android-apk] ERROR: Unexpected bundled ASR model weights found inside APK!" >&2
    exit 1
fi

# Verify 16 KB (0x4000) ELF PT_LOAD alignment on all arm64-v8a shared libraries
READOBJ="$(find "${SDK_ROOT}/ndk" -name "llvm-readobj" 2>/dev/null | head -n 1 || true)"
if [[ -n "${READOBJ}" ]]; then
    TMP_SO_DIR="${ANDROID_ROOT}/build/.elf_check"
    rm -rf "${TMP_SO_DIR}"
    mkdir -p "${TMP_SO_DIR}"
    unzip -q "${UNSIGNED_APK}" "lib/arm64-v8a/*.so" -d "${TMP_SO_DIR}"
    for so_file in "${TMP_SO_DIR}/lib/arm64-v8a/"*.so; do
        if "${READOBJ}" --program-headers "${so_file}" | awk '
            /Type: PT_LOAD/ { in_load=1 }
            in_load && /Alignment:/ {
                if ($2 < 16384) { exit 2 }
                in_load=0
            }
        '; then
            echo "[build-android-apk] Verified 16 KB ELF alignment: $(basename "${so_file}")"
        else
            echo "[build-android-apk] ERROR: $(basename "${so_file}") is NOT 16 KB ELF aligned!" >&2
            rm -rf "${TMP_SO_DIR}"
            exit 1
        fi
    done
    rm -rf "${TMP_SO_DIR}"
fi

mkdir -p "${OUT_DIR}"
OUT_DIR_ABS="$(cd "${OUT_DIR}" && pwd)"
APK_NAME="VoxNexus-ASR-Android-${VERSION}.apk"
ALIGNED_APK="${OUT_DIR_ABS}/.aligned-${APK_NAME}"
FINAL_APK="${OUT_DIR_ABS}/${APK_NAME}"

"${ZIPALIGN}" -f 4 "${UNSIGNED_APK}" "${ALIGNED_APK}"

if [[ -n "${KEYSTORE_PATH:-}" ]]; then
    ALIAS="${KEYSTORE_ALIAS:-voxnexus-asr-release}"
    if [[ -z "${KEYSTORE_PASS_FILE:-}" || ! -f "${KEYSTORE_PASS_FILE}" ]]; then
        echo "[build-android-apk] ERROR: KEYSTORE_PASS_FILE must point to password file when KEYSTORE_PATH is set." >&2
        rm -f "${ALIGNED_APK}"
        exit 1
    fi
    KPW="$(tr -d '\r\n' < "${KEYSTORE_PASS_FILE}")"
    "${APKSIGNER}" sign \
        --v1-signing-enabled false \
        --v2-signing-enabled true \
        --v3-signing-enabled true \
        --v4-signing-enabled false \
        --ks "${KEYSTORE_PATH}" \
        --ks-key-alias "${ALIAS}" \
        --ks-pass "pass:${KPW}" \
        --key-pass "pass:${KPW}" \
        --out "${FINAL_APK}" \
        "${ALIGNED_APK}"
    rm -f "${ALIGNED_APK}" "${FINAL_APK}.idsig"
    "${APKSIGNER}" verify -v --print-certs "${FINAL_APK}"
else
    mv "${ALIGNED_APK}" "${FINAL_APK}"
    echo "[build-android-apk] Produced zipaligned unsigned APK (set KEYSTORE_PATH to sign): ${FINAL_APK}"
fi

(cd "${OUT_DIR_ABS}" && shasum -a 256 "${APK_NAME}" > "${APK_NAME}.sha256")
echo "[build-android-apk] Artifact ready: ${FINAL_APK}"
cat "${FINAL_APK}.sha256"
