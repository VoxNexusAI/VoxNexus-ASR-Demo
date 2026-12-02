#!/usr/bin/env bash
# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0
#
# Turnkey 1-command personal launcher for VoxNexus OpenASR Self-Hosted Web Studio.
# Sets up an isolated .venv, installs minimal Python dependencies, stages the
# SHA-256-verified VoxNexus-sherpa-mnn native SDK, and starts http://127.0.0.1:7860.

set -euo pipefail

WEB_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "${WEB_ROOT}"

PYTHON_BIN="${PYTHON_BIN:-python3}"
if ! command -v "${PYTHON_BIN}" >/dev/null 2>&1; then
  echo "[run-local] ERROR: python3 (>= 3.9) is required." >&2
  exit 1
fi

if [[ ! -x "${WEB_ROOT}/.venv/bin/python" ]]; then
  echo "[run-local] Creating isolated virtual environment at ${WEB_ROOT}/.venv ..."
  "${PYTHON_BIN}" -m venv "${WEB_ROOT}/.venv"
fi

echo "[run-local] Installing Python requirements ..."
"${WEB_ROOT}/.venv/bin/pip" install -q --upgrade pip
"${WEB_ROOT}/.venv/bin/pip" install -q -r "${WEB_ROOT}/requirements.txt"

bash "${WEB_ROOT}/scripts/fetch-prebuilt-sdk.sh"

export VOXNEXUS_MODELS_DIR="${VOXNEXUS_MODELS_DIR:-${WEB_ROOT}/models}"
mkdir -p "${VOXNEXUS_MODELS_DIR}/zh" "${VOXNEXUS_MODELS_DIR}/en"

export VOXNEXUS_HOST="${VOXNEXUS_HOST:-127.0.0.1}"
export VOXNEXUS_PORT="${VOXNEXUS_PORT:-7860}"

echo "[run-local] Starting VoxNexus OpenASR Web Studio at http://${VOXNEXUS_HOST}:${VOXNEXUS_PORT} ..."
exec "${WEB_ROOT}/.venv/bin/python" "${WEB_ROOT}/app.py" "$@"
