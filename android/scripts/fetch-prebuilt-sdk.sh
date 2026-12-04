#!/usr/bin/env bash
# Copyright 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Fetches and stages the official VoxNexus-sherpa-mnn Android prebuilt SDK
# (arm64-v8a and armeabi-v7a) into third_party/VoxNexus-sherpa-mnn/.
# Note: CMake SHARED IMPORTED targets in app/src/main/cpp/CMakeLists.txt
# automatically package libMNN.so and libsherpa-mnn-c-api.so into the APK.
#
# Environment overrides:
#   LOCAL_RELEASE_DIR           Optional local directory containing release .tar.gz files
#   VOXNEXUS_SHERPA_MNN_VERSION Release tag (default: v0.1.0)
#   VOXNEXUS_RELEASE_BASE_URL   Base download URL when LOCAL_RELEASE_DIR is unset

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
VERSION="${VOXNEXUS_SHERPA_MNN_VERSION:-v0.1.0}"
BASE_URL="${VOXNEXUS_RELEASE_BASE_URL:-https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn/releases/download/${VERSION}}"
DEST_ROOT="${REPO_ROOT}/third_party/VoxNexus-sherpa-mnn"

mkdir -p "${DEST_ROOT}"

for ABI in arm64-v8a armeabi-v7a; do
    ABI_DIR="${DEST_ROOT}/${ABI}"

    if [[ ! -d "${ABI_DIR}/lib" ]] || ! compgen -G "${ABI_DIR}/lib/lib*" > /dev/null; then
        TARBALL="VoxNexus-sherpa-mnn-${VERSION}-android-${ABI}.tar.gz"
        TMP_TAR="${DEST_ROOT}/${TARBALL}"
        TMP_EXTRACT="${DEST_ROOT}/.extract_${ABI}"

        if [[ -n "${LOCAL_RELEASE_DIR:-}" && -f "${LOCAL_RELEASE_DIR}/${TARBALL}" ]]; then
            echo "[fetch-prebuilt-sdk] Using local release archive: ${LOCAL_RELEASE_DIR}/${TARBALL}"
            cp "${LOCAL_RELEASE_DIR}/${TARBALL}" "${TMP_TAR}"
        else
            URL="${BASE_URL}/${TARBALL}"
            echo "[fetch-prebuilt-sdk] Downloading ${URL} ..."
            curl -fL --retry 3 -o "${TMP_TAR}" "${URL}"
        fi

        rm -rf "${TMP_EXTRACT}" "${ABI_DIR}"
        mkdir -p "${TMP_EXTRACT}"
        tar -xzf "${TMP_TAR}" -C "${TMP_EXTRACT}"
        EXTRACTED_TOP="$(find "${TMP_EXTRACT}" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
        mv "${EXTRACTED_TOP}" "${ABI_DIR}"
        rm -rf "${TMP_EXTRACT}" "${TMP_TAR}"
    fi

    echo "[fetch-prebuilt-sdk] Staged ${ABI} SDK at ${ABI_DIR}"
done
