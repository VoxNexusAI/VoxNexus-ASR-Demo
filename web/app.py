#!/usr/bin/env python3
# Copyright (c) 2026 VoxNexus
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
"""VoxNexus OpenASR — Self-Hosted Web Studio.

Turnkey personal and team-intranet Gradio 5 web deployment powered by the
VoxNexus-sherpa-mnn C API (Linux .so & macOS .dylib) and MIT Silero VAD.
"""

from __future__ import annotations

import argparse
import base64
import html
import inspect
import os
from pathlib import Path
import re
import shutil
import tempfile
import threading
import urllib.error
import urllib.request
from typing import Any, Dict, Iterator, List, Optional, Tuple
import zipfile

import gradio as gr
import numpy as np
import soundfile as sf

from mnn_engine import (
    VoxNexusSherpaMnnEngine,
    capture_ui_shell_baseline_mb,
    detect_host_platform,
    read_idle_telemetry,
    read_process_memory_mb,
)

WEB_ROOT = Path(__file__).resolve().parent
REPO_ROOT = WEB_ROOT.parent
CACHE_ROOT = Path(os.environ.get("VOXNEXUS_CACHE_DIR", "/tmp/voxnexus_openasr_cache"))

URL_HF_ORG = "https://huggingface.co/voxnexusai"
URL_HF_ZH = "https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1"
URL_HF_EN = "https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1"
URL_PUBLIC_SPACE = "https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo"
URL_COMMERCIAL_REGISTER = "https://voxnexus.ai/community-license/register"
URL_GH_ENGINE = "https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn"

CORE_MODEL_FILES = ("encoder.mnn", "decoder.mnn", "joiner.mnn", "tokens.txt")

LANG_SPECS: Dict[str, Dict[str, str]] = {
    "zh": {
        "label": "Chinese (ZH-28M)",
        "model_id": "VoxNexus-ASR-zh-28M-v1",
        "repo_id": "voxnexusai/VoxNexus-ASR-zh-28M-v1",
        "zip_name": "VoxNexus-ASR-zh-mnn.zip",
        "size_label": "29.51 MiB",
        "hf_url": URL_HF_ZH,
        "zip_url": f"{URL_HF_ZH}/resolve/main/VoxNexus-ASR-zh-mnn.zip",
        "sample_name": "sample_zh_16k.wav",
        "notice_tpl": "MODEL_NOTICE_ZH.txt",
    },
    "en": {
        "label": "English (EN-24M)",
        "model_id": "VoxNexus-ASR-en-24M-v1",
        "repo_id": "voxnexusai/VoxNexus-ASR-en-24M-v1",
        "zip_name": "VoxNexus-ASR-en-mnn.zip",
        "size_label": "24.50 MiB",
        "hf_url": URL_HF_EN,
        "zip_url": f"{URL_HF_EN}/resolve/main/VoxNexus-ASR-en-mnn.zip",
        "sample_name": "sample_en_16k.wav",
        "notice_tpl": "MODEL_NOTICE_EN.txt",
    },
}

DEFAULT_COMPANION_LICENSE = (
    "VoxNexus ASR Community License 1.0\n"
    "Copyright (c) 2026 VoxNexus\n\n"
    "Free for evaluation, academic research, and non-commercial use.\n"
    "Commercial deployment requires registration at:\n"
    "https://voxnexus.ai/community-license/register\n"
)

_ENGINE_CACHE_LOCK = threading.Lock()
_ENGINE_CACHE: Dict[Tuple[str, str, int], VoxNexusSherpaMnnEngine] = {}


# =====================================================================
# Path Resolution, Sanitized Display & Companion License Provisioning
# =====================================================================

def configured_models_root() -> Path:
    raw = os.environ.get("VOXNEXUS_MODELS_DIR", "").strip()
    if raw:
        return Path(raw)
    docker_default = Path("/models")
    if docker_default.is_dir():
        return docker_default
    return WEB_ROOT / "models"


def sanitize_display_path(path: Path) -> str:
    """Formats filesystem paths cleanly for UI display without leaking host usernames."""
    override = os.environ.get("VOXNEXUS_DISPLAY_MODELS_DIR", "").strip()
    if override and path == configured_models_root():
        return override
    try:
        rel = path.resolve().relative_to(WEB_ROOT.resolve())
        return f"./{rel.as_posix()}"
    except Exception:
        pass
    try:
        home = Path.home().resolve()
        rel_home = path.resolve().relative_to(home)
        return f"~/{rel_home.as_posix()}"
    except Exception:
        return path.as_posix()


def find_asset_file(filename: str) -> Optional[Path]:
    candidates: List[Path] = []
    env_rt = os.environ.get("VOXNEXUS_RUNTIME_DIR", "").strip()
    if env_rt:
        candidates.append(Path(env_rt) / "assets" / filename)
    candidates.extend(
        [
            WEB_ROOT / "runtime" / "assets" / filename,
            REPO_ROOT / "assets" / filename,
            REPO_ROOT / "macos" / "VoxNexusOpenASR" / "Resources" / filename,
            REPO_ROOT / "ios" / "VoxNexusOpenASR" / "Resources" / filename,
            REPO_ROOT / "android" / "app" / "src" / "main" / "assets" / "vad" / filename,
            REPO_ROOT / "android" / "app" / "src" / "main" / "assets" / "samples" / filename,
        ]
    )
    for p in candidates:
        if p.is_file():
            return p
    return None


def is_complete_model_dir(directory: Path) -> bool:
    return directory.is_dir() and all((directory / name).is_file() for name in CORE_MODEL_FILES)


def ensure_companion_license_files(model_dir: Path, lang: str) -> None:
    """Provisions companion LICENSE and NOTICE files if writable and missing."""
    lic_path = model_dir / "LICENSE"
    not_path = model_dir / "NOTICE"
    try:
        if not lic_path.is_file():
            tpl = find_asset_file("MODEL_LICENSE_DEFAULT.txt")
            lic_text = tpl.read_text(encoding="utf-8") if tpl else DEFAULT_COMPANION_LICENSE
            lic_path.write_text(lic_text, encoding="utf-8")
        if not not_path.is_file():
            tpl_n = find_asset_file(LANG_SPECS[lang]["notice_tpl"])
            notice_text = (
                tpl_n.read_text(encoding="utf-8")
                if tpl_n
                else (
                    f"{LANG_SPECS[lang]['model_id']}\n"
                    f"Source: {LANG_SPECS[lang]['hf_url']}\n"
                    f"Commercial License Portal: {URL_COMMERCIAL_REGISTER}\n"
                )
            )
            not_path.write_text(notice_text, encoding="utf-8")
    except OSError:
        # Read-only Docker volume (/models:ro) — keep mounted directory untouched
        pass


def resolve_model_dir(lang: str) -> Optional[Path]:
    root = configured_models_root()
    candidates = [
        root / lang,
        root / f"vox-asr-{lang}",
        root / LANG_SPECS[lang]["model_id"],
        CACHE_ROOT / "models" / lang,
        WEB_ROOT / "models" / lang,
    ]
    for cand in candidates:
        if is_complete_model_dir(cand):
            ensure_companion_license_files(cand, lang)
            return cand
    return None


def writable_install_dir(lang: str) -> Path:
    """Returns configured models/<lang> if writable, else falls back to writable cache."""
    primary = configured_models_root() / lang
    try:
        primary.mkdir(parents=True, exist_ok=True)
        probe = primary / ".write_probe"
        probe.write_bytes(b"ok")
        probe.unlink(missing_ok=True)
        return primary
    except OSError:
        fallback = CACHE_ROOT / "models" / lang
        fallback.mkdir(parents=True, exist_ok=True)
        return fallback


def normalize_model_filename(raw_name: str) -> Optional[str]:
    base = Path(raw_name).name.strip()
    cleaned = re.sub(r"\s*\(\d+\)(?=\.[^.]+$)", "", base)
    cleaned = re.sub(r"-\d+(?=\.[^.]+$)", "", cleaned)
    lower = cleaned.lower()
    mapping = {
        "encoder.mnn": "encoder.mnn",
        "decoder.mnn": "decoder.mnn",
        "joiner.mnn": "joiner.mnn",
        "tokens.txt": "tokens.txt",
        "license": "LICENSE",
        "license.txt": "LICENSE",
        "notice": "NOTICE",
        "notice.txt": "NOTICE",
    }
    return mapping.get(lower)


def detect_zip_language(filename: str, fallback_lang: str) -> str:
    low = filename.lower()
    if "-en" in low or "_en" in low or "en-24m" in low:
        return "en"
    if "-zh" in low or "_zh" in low or "zh-28m" in low:
        return "zh"
    return fallback_lang


def extract_model_zip_safely(zip_path: Path, target_lang: str) -> Tuple[str, Path]:
    if not zipfile.is_zipfile(zip_path):
        raise ValueError(f"{zip_path.name} is not a valid .zip archive.")

    dest_dir = writable_install_dir(target_lang)
    with tempfile.TemporaryDirectory(prefix="voxnexus_zip_") as tmp_str:
        tmp_dir = Path(tmp_str)
        found_files: Dict[str, Path] = {}
        with zipfile.ZipFile(zip_path, "r") as zf:
            for member in zf.infolist():
                if member.is_dir():
                    continue
                norm = normalize_model_filename(member.filename)
                if not norm:
                    continue
                out_file = (tmp_dir / norm).resolve()
                if tmp_dir.resolve() not in out_file.parents:
                    raise ValueError("Blocked unsafe archive entry path.")
                with zf.open(member, "r") as src, open(out_file, "wb") as dst:
                    shutil.copyfileobj(src, dst)
                found_files[norm] = out_file

        missing = [req for req in CORE_MODEL_FILES if req not in found_files]
        if missing:
            raise ValueError(
                f"Archive is missing required files: {', '.join(missing)}. "
                f"Expected {LANG_SPECS[target_lang]['zip_name']}."
            )

        dest_dir.mkdir(parents=True, exist_ok=True)
        for canonical_name, staged_file in found_files.items():
            shutil.copy2(staged_file, dest_dir / canonical_name)
        ensure_companion_license_files(dest_dir, target_lang)

    return target_lang, dest_dir


def download_gated_zip_with_token(lang: str, token: str) -> Path:
    clean_token = (token or os.environ.get("HF_TOKEN", "")).strip()
    if not clean_token:
        raise ValueError(
            "Please paste a Read-scoped Hugging Face token (hf_...) or upload the .zip bundle above."
        )
    spec = LANG_SPECS[lang]
    req = urllib.request.Request(
        spec["zip_url"],
        headers={
            "Authorization": f"Bearer {clean_token}",
            "User-Agent": "VoxNexus-OpenASR-Web/0.1.0",
        },
    )
    with tempfile.TemporaryDirectory(prefix="voxnexus_dl_") as tmp_str:
        dl_zip = Path(tmp_str) / spec["zip_name"]
        try:
            with urllib.request.urlopen(req, timeout=180) as resp, open(dl_zip, "wb") as out:
                shutil.copyfileobj(resp, out)
        except urllib.error.HTTPError as exc:
            if exc.code in (401, 403):
                raise RuntimeError(
                    f"Hugging Face returned HTTP {exc.code} (gated repository access required). "
                    f"1) Unlock {spec['hf_url']} once on Hugging Face. "
                    f"2) Register commercial deployments at {URL_COMMERCIAL_REGISTER}. "
                    f"3) Verify your hf_... token has Read permission for gated repos."
                ) from exc
            raise RuntimeError(f"Download failed with HTTP {exc.code}: {exc.reason}") from exc
        except Exception as exc:
            raise RuntimeError(f"Network error while downloading {spec['zip_name']}: {exc}") from exc

        _, installed_dir = extract_model_zip_safely(dl_zip, lang)
        return installed_dir


# =====================================================================
# Engine Lifecycle & Audio Processing
# =====================================================================

def get_or_create_engine(lang: str, num_threads: int) -> VoxNexusSherpaMnnEngine:
    model_dir = resolve_model_dir(lang)
    if model_dir is None:
        spec = LANG_SPECS[lang]
        raise gr.Error(
            f"{spec['model_id']} is not installed yet. Use the 'Model Setup & Commercial License' "
            f"panel on the left to upload {spec['zip_name']}, download with HF_TOKEN, or mount VOXNEXUS_MODELS_DIR."
        )

    key = (lang, str(model_dir.resolve()), int(num_threads))
    with _ENGINE_CACHE_LOCK:
        cached = _ENGINE_CACHE.get(key)
        if cached is not None:
            return cached
        # Keep only a single resident model in RAM so ASR memory reflects active engine
        for stale_key in list(_ENGINE_CACHE.keys()):
            stale_eng = _ENGINE_CACHE.pop(stale_key, None)
            if stale_eng is not None:
                stale_eng.close()
        vad_path = find_asset_file("silero_vad.mnn")
        engine = VoxNexusSherpaMnnEngine(
            model_dir=model_dir,
            vad_model_path=vad_path,
            num_threads=int(num_threads),
        )
        _ENGINE_CACHE[key] = engine
        return engine


def invalidate_engine_cache(lang: Optional[str] = None) -> None:
    with _ENGINE_CACHE_LOCK:
        to_remove = [k for k in _ENGINE_CACHE if lang is None or k[0] == lang]
        for k in to_remove:
            eng = _ENGINE_CACHE.pop(k, None)
            if eng is not None:
                eng.close()


def evict_non_matching_engines(lang: str, num_threads: int) -> float:
    """Evicts cached engines not matching (lang, num_threads); returns resident cold_load_ms if matched."""
    model_dir = resolve_model_dir(lang)
    target_key = (
        (lang, str(model_dir.resolve()), int(num_threads))
        if model_dir is not None
        else None
    )
    with _ENGINE_CACHE_LOCK:
        for k in list(_ENGINE_CACHE.keys()):
            if k != target_key:
                eng = _ENGINE_CACHE.pop(k, None)
                if eng is not None:
                    eng.close()
        if target_key is not None and target_key in _ENGINE_CACHE:
            return float(_ENGINE_CACHE[target_key].cold_load_ms)
        return 0.0


def load_audio_16k_mono(audio_source: Any) -> np.ndarray:
    if audio_source is None:
        raise gr.Error("Please record from your microphone, upload an audio file, or click a 4.0s sample button.")

    if isinstance(audio_source, (str, Path)):
        data, sr = sf.read(str(audio_source), dtype="float32", always_2d=False)
    elif isinstance(audio_source, tuple) and len(audio_source) == 2:
        sr, raw = audio_source
        arr = np.asarray(raw)
        if np.issubdtype(arr.dtype, np.integer):
            info = np.iinfo(arr.dtype)
            scale = float(max(abs(info.min), info.max))
            data = arr.astype(np.float32) / max(1.0, scale)
        else:
            data = arr.astype(np.float32)
    else:
        raise gr.Error("Unsupported audio input format.")

    if data.ndim == 2:
        data = np.mean(data, axis=1, dtype="float32")
    if len(data) == 0 or int(sr) <= 0:
        raise gr.Error("Audio clip is empty.")

    if int(sr) != 16000:
        duration = len(data) / float(sr)
        out_len = max(1, int(round(duration * 16000)))
        x_old = np.linspace(0.0, 1.0, num=len(data), endpoint=False)
        x_new = np.linspace(0.0, 1.0, num=out_len, endpoint=False)
        data = np.interp(x_new, x_old, data).astype(np.float32)

    return np.ascontiguousarray(data, dtype=np.float32)


# =====================================================================
# HTML Renderers (Header, Model Status Strip, 4-Metric Telemetry HUD)
# =====================================================================

def _brand_logo_html() -> str:
    svg_path = find_asset_file("voxnexus-logo-dark.svg")
    if svg_path and svg_path.is_file():
        b64 = base64.b64encode(svg_path.read_bytes()).decode("ascii")
        return f'<img src="data:image/svg+xml;base64,{b64}" alt="VoxNexus" class="vn-logo" />'
    return '<div class="vn-logo-fallback">VoxNexus</div>'


def render_header_html() -> str:
    plat = detect_host_platform()
    return f"""
    <div class="vn-header-card">
      <div class="vn-header-left">
        {_brand_logo_html()}
        <div>
          <div class="vn-title-row">
            <span class="vn-title">VoxNexus OpenASR — Self-Hosted Web Studio</span>
            <span class="vn-badge">v0.1.0 · {html.escape(plat)} · Silero VAD</span>
          </div>
          <div class="vn-subtitle">
            100% Private Personal &amp; Intranet Speech Recognition · C/C++ MNN W8 Runtime · Zero Cloud Upload
          </div>
        </div>
      </div>
      <div class="vn-header-links">
        <a href="{URL_HF_ORG}" target="_blank" rel="noopener" class="vn-link-pill">Hugging Face Models</a>
        <a href="{URL_COMMERCIAL_REGISTER}" target="_blank" rel="noopener" class="vn-link-pill vn-link-accent">Commercial License</a>
        <a href="{URL_PUBLIC_SPACE}" target="_blank" rel="noopener" class="vn-link-pill">Public Web Arena</a>
        <a href="{URL_GH_ENGINE}" target="_blank" rel="noopener" class="vn-link-pill">C/C++ Engine</a>
      </div>
    </div>
    """


def render_model_status_html(note: str = "") -> str:
    zh_dir = resolve_model_dir("zh")
    en_dir = resolve_model_dir("en")
    vad_ok = find_asset_file("silero_vad.mnn") is not None
    mount_disp = html.escape(sanitize_display_path(configured_models_root()))

    def pill(label: str, ready: bool) -> str:
        cls = "vn-status-ok" if ready else "vn-status-warn"
        state = "Ready" if ready else "Not Installed"
        return f'<span class="vn-status-pill {cls}"><span class="vn-dot"></span>{html.escape(label)}: {state}</span>'

    note_block = (
        f'<div class="vn-status-note">{html.escape(note)}</div>'
        if note
        else f'<div class="vn-status-note">Mounted model root: <code>{mount_disp}/{{zh,en}}</code></div>'
    )
    return f"""
    <div class="vn-status-box">
      <div class="vn-status-pills">
        {pill("ZH-28M", zh_dir is not None)}
        {pill("EN-24M", en_dir is not None)}
        {pill("Silero VAD", vad_ok)}
      </div>
      {note_block}
    </div>
    """


def _render_metric_card_html(
    title: str,
    badge: Optional[str],
    value: str,
    primary_detail: str,
    system_detail: str,
    accent: str,
) -> str:
    badge_html = (
        f'<span class="vn-card-badge vn-badge-{accent}">{html.escape(badge)}</span>'
        if badge
        else ""
    )
    return f"""
        <div class="vn-metric-card">
          <div class="vn-metric-top">
            <span class="vn-metric-title">{html.escape(title)}</span>
            <span class="vn-metric-top-right">{badge_html}<span class="vn-dot-{accent}"></span></span>
          </div>
          <div class="vn-metric-val">{html.escape(value)}</div>
          <div class="vn-metric-primary vn-accent-{accent}">{html.escape(primary_detail)}</div>
          <div class="vn-metric-divider"></div>
          <div class="vn-metric-sys">{html.escape(system_detail)}</div>
        </div>"""


def _cached_cold_load_ms(lang: str, threads: int) -> float:
    model_dir = resolve_model_dir(lang)
    if model_dir is None:
        return 0.0
    key = (lang, str(model_dir.resolve()), int(threads))
    with _ENGINE_CACHE_LOCK:
        eng = _ENGINE_CACHE.get(key)
        return float(eng.cold_load_ms) if eng is not None else 0.0


def render_telemetry_hud(
    metrics: Optional[Dict[str, Any]] = None,
    *,
    lang: str = "zh",
    mode: str = "streaming",
    threads: int = 2,
) -> str:
    snap = (
        metrics
        if metrics is not None
        else read_idle_telemetry(
            threads=int(threads),
            mode=mode,
            model_installed=(resolve_model_dir(lang) is not None),
            cold_load_ms=_cached_cold_load_ms(lang, int(threads)),
        )
    )

    has_run = bool(snap.get("has_run_stats", "rtf" in snap))
    is_stream = str(snap.get("mode", mode)).lower().startswith("stream")
    th = max(1, int(snap.get("threads", threads)))

    # 1. RTF card
    rtf_val = float(snap.get("rtf", 0.0))
    decode_ms = float(snap.get("latency_ms", 0.0))
    audio_sec = float(snap.get("audio_sec", 0.0))
    cold_ms = float(snap.get("cold_load_ms", 0.0))
    rtf_badge = f"{1.0 / rtf_val:.1f}x RT" if (has_run and rtf_val > 0.0001) else None
    rtf_headline = f"{rtf_val:.4f}" if has_run else "--"
    rtf_primary = (
        f"Compute {decode_ms:.1f} ms / {audio_sec:.1f} s"
        if (has_run and decode_ms > 0.0)
        else "ASR Compute / Audio"
    )
    rtf_sys = f"Cold Load: {cold_ms:.1f} ms" if cold_ms > 0.0 else "Cold Load: -- ms"

    # 2. First Token / Decode Latency card
    lat_title = "FIRST TOKEN (TTFT)" if is_stream else "DECODE LATENCY"
    lat_badge = "60ms" if is_stream else "VAD"
    lat_ms = float(snap.get("first_token_ms", decode_ms))
    lat_headline = f"{lat_ms:.1f} ms" if has_run else "-- ms"
    lat_primary = (
        (f"Total Compute: {decode_ms:.1f} ms" if is_stream else "VAD + Segment Decode")
        if has_run
        else ("60 ms Chunk Streaming" if is_stream else "VAD + Segment Decode")
    )
    vad_segs = int(snap.get("vad_segments", 0))
    lat_sys = f"Silero VAD: {vad_segs} seg" if has_run else "Silero VAD: Standby"

    # 3. ASR Memory card (isolated ASR MB vs Host/Container RAM + UI Shell)
    engine_loaded = bool(snap.get("engine_loaded", False))
    model_installed = bool(snap.get("model_installed", resolve_model_dir(lang) is not None))
    asr_mem_cur = float(snap.get("asr_mem_current_mb", 0.0))
    asr_mem_avg = float(snap.get("asr_mem_avg_mb", asr_mem_cur))
    asr_mem_peak = float(snap.get("asr_mem_peak_mb", asr_mem_avg))
    ui_shell_mb = float(snap.get("ui_shell_mb", snap.get("memory_mb", read_process_memory_mb())))
    sys_used_gb = float(snap.get("sys_mem_used_gb", 0.0))
    sys_tot_gb = float(snap.get("sys_mem_total_gb", 0.0))
    sys_mem_pct = (sys_used_gb * 100.0 / sys_tot_gb) if sys_tot_gb > 0.0 else 0.0

    mem_badge = "FILE AVG" if has_run else "IDLE"
    mem_headline_mb = asr_mem_avg if has_run else asr_mem_cur
    if has_run:
        mem_primary = f"ASR Avg {asr_mem_avg:.1f} · Peak {asr_mem_peak:.1f} MB"
    elif engine_loaded and asr_mem_cur > 0.1:
        mem_primary = "ASR Model Resident (Idle)"
    elif model_installed:
        mem_primary = "ASR Standby (On-Demand)"
    else:
        mem_primary = "No ASR Model Installed"
    mem_sys = f"Sys {sys_used_gb:.1f}/{sys_tot_gb:.0f} GB ({sys_mem_pct:.0f}%) · UI {ui_shell_mb:.0f}M"

    # 4. ASR CPU Load card (0-100% of effective logical cores / container vCPU quota)
    asr_cpu_cur = float(snap.get("asr_cpu_current_pct", 0.0))
    asr_cpu_avg = float(snap.get("asr_cpu_avg_pct", asr_cpu_cur))
    asr_cpu_peak = float(snap.get("asr_cpu_peak_pct", asr_cpu_avg))
    sys_cpu_other = float(snap.get("sys_cpu_other_pct", 0.0))
    eff_cores = float(snap.get("effective_cores", snap.get("logical_cores", 1)))
    is_cg_quota = bool(snap.get("is_cgroup_cpu_quota", False))

    cpu_badge = f"AVG {th}T" if has_run else f"{th}T"
    cpu_headline_pct = asr_cpu_avg if has_run else asr_cpu_cur
    cpu_primary = (
        f"ASR Avg {asr_cpu_avg:.1f}% · Peak {asr_cpu_peak:.1f}%"
        if has_run
        else f"ASR Idle ({th}-Thread Engine)"
    )
    if is_cg_quota and abs(eff_cores - round(eff_cores)) >= 0.05:
        core_label = f"{eff_cores:.1f}-vCPU"
    elif is_cg_quota:
        core_label = f"{max(1, int(round(eff_cores)))}-vCPU"
    else:
        core_label = f"{max(1, int(round(eff_cores)))}-Core"
    cpu_sys = f"Sys Other {sys_cpu_other:.1f}% · {core_label}"

    cards_html = "".join(
        [
            _render_metric_card_html("RTF", rtf_badge, rtf_headline, rtf_primary, rtf_sys, "cyan"),
            _render_metric_card_html(lat_title, lat_badge, lat_headline, lat_primary, lat_sys, "blue"),
            _render_metric_card_html("ASR MEMORY", mem_badge, f"{mem_headline_mb:.1f} MB", mem_primary, mem_sys, "green"),
            _render_metric_card_html("ASR CPU LOAD", cpu_badge, f"{cpu_headline_pct:.1f} %", cpu_primary, cpu_sys, "violet"),
        ]
    )

    if has_run:
        strip_html = f"""
        <div class="vn-hud-strip">
          <span>Audio: {audio_sec:.2f} s · Total Compute: {decode_ms:.1f} ms · {th}T CPU</span>
          <span class="vn-strip-cyan">Silero VAD: {vad_segs} speech seg · Zero Cloud Upload</span>
        </div>"""
    else:
        mode_desc = "60 ms Streaming" if is_stream else "Offline File"
        strip_html = f"""
        <div class="vn-hud-strip">
          <span>Mode: {mode_desc} · {th}T Engine Ready</span>
          <span>Silero VAD: Standby · 100% Local Inference</span>
        </div>"""

    return f"""
    <div class="vn-hud-wrap">
      <div class="vn-hud-grid">{cards_html}
      </div>{strip_html}
    </div>
    """


# =====================================================================
# Gradio Event Handlers
# =====================================================================

def on_upload_model_zip(zip_file: Optional[str], current_lang_choice: str) -> Tuple[str, str]:
    if not zip_file:
        raise gr.Error("Please select VoxNexus-ASR-zh-mnn.zip or VoxNexus-ASR-en-mnn.zip first.")
    fallback = "en" if current_lang_choice.startswith("en") else "zh"
    zip_p = Path(zip_file)
    target_lang = detect_zip_language(zip_p.name, fallback)
    try:
        installed_lang, dest = extract_model_zip_safely(zip_p, target_lang)
        invalidate_engine_cache(installed_lang)
        msg = (
            f"Installed {LANG_SPECS[installed_lang]['model_id']} into "
            f"{sanitize_display_path(dest)} (with companion LICENSE & NOTICE)."
        )
        return render_model_status_html(msg), installed_lang
    except Exception as exc:
        raise gr.Error(str(exc)) from exc


def on_download_hf_model(lang: str, hf_token: str) -> str:
    try:
        dest = download_gated_zip_with_token(lang, hf_token)
        invalidate_engine_cache(lang)
        msg = (
            f"Downloaded & verified {LANG_SPECS[lang]['model_id']} -> "
            f"{sanitize_display_path(dest)}"
        )
        return render_model_status_html(msg)
    except Exception as exc:
        raise gr.Error(str(exc)) from exc


def on_scan_local_models(custom_dir_str: str) -> str:
    custom = custom_dir_str.strip()
    if custom:
        cand = Path(custom).expanduser()
        if not cand.exists():
            raise gr.Error(f"Directory does not exist: {custom}")
        imported: List[str] = []
        for lang in ("zh", "en"):
            sub = cand / lang
            src = sub if is_complete_model_dir(sub) else (cand if is_complete_model_dir(cand) else None)
            if src is not None:
                # Match single-folder language via blank penalty heuristic if top-level
                if src == cand and (cand / "zh").is_dir() is False and (cand / "en").is_dir() is False:
                    from mnn_engine import infer_default_blank_penalty

                    detected = "zh" if infer_default_blank_penalty(src / "tokens.txt") > 0.1 else "en"
                    if detected != lang:
                        continue
                dst = writable_install_dir(lang)
                if src.resolve() != dst.resolve():
                    for fname in (*CORE_MODEL_FILES, "LICENSE", "NOTICE"):
                        fsrc = src / fname
                        if fsrc.is_file():
                            shutil.copy2(fsrc, dst / fname)
                ensure_companion_license_files(dst, lang)
                invalidate_engine_cache(lang)
                imported.append(LANG_SPECS[lang]["model_id"])
        if not imported:
            raise gr.Error(
                "No complete model directory found (expected encoder.mnn, decoder.mnn, joiner.mnn, tokens.txt)."
            )
        return render_model_status_html(f"Imported local weights: {', '.join(imported)}")

    invalidate_engine_cache(None)
    found = [LANG_SPECS[k]["model_id"] for k in ("zh", "en") if resolve_model_dir(k) is not None]
    summary = (
        f"Detected ready models: {', '.join(found)}"
        if found
        else f"No models found yet in {sanitize_display_path(configured_models_root())}/{{zh,en}}"
    )
    return render_model_status_html(summary)


def run_recognition(
    audio_input: Any,
    lang: str,
    mode: str,
    threads: int,
) -> Tuple[str, str]:
    samples_16k = load_audio_16k_mono(audio_input)
    engine = get_or_create_engine(lang, int(threads))
    res = engine.transcribe(samples_16k, mode=mode, use_vad=True, chunk_ms=60)
    res["model_installed"] = True
    transcript = res["text"] or "(No speech detected)"
    if mode == "offline" and len(res.get("segments", [])) > 1:
        lines = [
            f"[{seg['start_s']:.2f}s - {seg['end_s']:.2f}s] {seg['text']}"
            for seg in res["segments"]
            if seg.get("text")
        ]
        if lines:
            transcript = "\n".join(lines)
    return render_telemetry_hud(res, lang=lang, mode=mode, threads=int(threads)), transcript


def run_builtin_sample(
    sample_lang: str,
    mode: str,
    threads: int,
) -> Tuple[Optional[str], str, str, str]:
    sample_file = find_asset_file(LANG_SPECS[sample_lang]["sample_name"])
    if sample_file is None:
        raise gr.Error(
            f"Built-in sample {LANG_SPECS[sample_lang]['sample_name']} not found. "
            "Run ./scripts/fetch-prebuilt-sdk.sh first."
        )
    hud_html, text = run_recognition(str(sample_file), sample_lang, mode, int(threads))
    return str(sample_file), sample_lang, hud_html, text


def on_idle_config_switch(lang: str, mode: str, threads: int) -> str:
    """Resets run stats to clean Idle on language/thread/mode switch while keeping live Sys telemetry."""
    th = max(1, int(threads))
    cold_ms = evict_non_matching_engines(lang, th)
    idle_snap = read_idle_telemetry(
        threads=th,
        mode=mode,
        model_installed=(resolve_model_dir(lang) is not None),
        cold_load_ms=cold_ms,
    )
    return render_telemetry_hud(idle_snap, lang=lang, mode=mode, threads=th)


def stream_transcribe_with_lock(
    audio_input: Any,
    lang: str,
    mode: str,
    threads: int,
) -> Iterator[Tuple[Any, ...]]:
    """Option B Config Lock: locks config radios & action buttons while running, unlocks in finally."""
    lock = gr.update(interactive=False)
    unlock = gr.update(interactive=True)
    yield (gr.update(), gr.update(), lock, lock, lock, lock, lock, lock)

    hud_upd: Any = gr.update()
    txt_upd: Any = gr.update()
    caught_exc: Optional[BaseException] = None
    aborted = False
    try:
        hud_html, transcript = run_recognition(audio_input, lang, mode, int(threads))
        hud_upd = hud_html
        txt_upd = transcript
    except GeneratorExit:
        aborted = True
        raise
    except BaseException as exc:
        caught_exc = exc
    finally:
        if not aborted:
            yield (hud_upd, txt_upd, unlock, unlock, unlock, unlock, unlock, unlock)

    if caught_exc is not None:
        if isinstance(caught_exc, gr.Error):
            raise caught_exc
        raise gr.Error(str(caught_exc)) from caught_exc


def stream_sample_with_lock(
    sample_lang: str,
    mode: str,
    threads: int,
) -> Iterator[Tuple[Any, ...]]:
    """Option B Config Lock for built-in 4.0s sample buttons with guaranteed finally unlock."""
    lock = gr.update(interactive=False)
    unlock = gr.update(interactive=True)
    yield (
        gr.update(),
        gr.update(value=sample_lang, interactive=False),
        gr.update(),
        gr.update(),
        lock,
        lock,
        lock,
        lock,
        lock,
    )

    aud_upd: Any = gr.update()
    hud_upd: Any = gr.update()
    txt_upd: Any = gr.update()
    caught_exc: Optional[BaseException] = None
    aborted = False
    try:
        sample_path, _, hud_html, transcript = run_builtin_sample(sample_lang, mode, int(threads))
        aud_upd = sample_path
        hud_upd = hud_html
        txt_upd = transcript
    except GeneratorExit:
        aborted = True
        raise
    except BaseException as exc:
        caught_exc = exc
    finally:
        if not aborted:
            yield (
                aud_upd,
                gr.update(value=sample_lang, interactive=True),
                hud_upd,
                txt_upd,
                unlock,
                unlock,
                unlock,
                unlock,
                unlock,
            )

    if caught_exc is not None:
        if isinstance(caught_exc, gr.Error):
            raise caught_exc
        raise gr.Error(str(caught_exc)) from caught_exc


# =====================================================================
# Studio Dark CSS & Gradio 5 Application Builder
# =====================================================================

STUDIO_CSS = """
:root, .dark {
  --vn-bg: #0b1220;
  --vn-card: #131d30;
  --vn-elevated: #19263e;
  --vn-border: #2b3d5e;
  --vn-text: #f4f7fc;
  --vn-sub: #a2b2cc;
  --vn-cyan: #09d5ee;
  --vn-blue: #2584ff;
  --vn-green: #10b981;
  --vn-amber: #f59e0b;
  --vn-violet: #7844ff;
}
body, .gradio-container {
  background: var(--vn-bg) !important;
  color: var(--vn-text) !important;
  max-width: 1380px !important;
  margin: 0 auto !important;
  padding: 12px 16px !important;
  font-family: -apple-system, BlinkMacSystemFont, "Inter", "Segoe UI", Roboto, sans-serif !important;
}
footer { display: none !important; }
.vn-header-card {
  display: flex; align-items: center; justify-content: space-between; flex-wrap: wrap; gap: 12px;
  background: var(--vn-card); border: 1px solid var(--vn-border); border-radius: 13px;
  padding: 12px 16px; margin-bottom: 6px;
}
.vn-header-left { display: flex; align-items: center; gap: 14px; }
.vn-logo { height: 32px; width: auto; display: block; }
.vn-logo-fallback { font-weight: 800; font-size: 18px; color: var(--vn-cyan); }
.vn-title-row { display: flex; align-items: center; gap: 9px; flex-wrap: wrap; }
.vn-title { font-size: 18px; font-weight: 700; color: var(--vn-text); letter-spacing: -0.01em; }
.vn-badge {
  font-size: 11px; font-weight: 600; font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  color: var(--vn-cyan); background: rgba(9, 213, 238, 0.14);
  border: 1px solid rgba(9, 213, 238, 0.35); border-radius: 999px; padding: 2px 9px;
}
.vn-subtitle { font-size: 12px; color: var(--vn-sub); margin-top: 2px; }
.vn-header-links { display: flex; align-items: center; gap: 7px; flex-wrap: wrap; }
.vn-link-pill {
  font-size: 11.5px; font-weight: 600; color: var(--vn-text) !important; text-decoration: none !important;
  background: var(--vn-elevated); border: 1px solid var(--vn-border); border-radius: 8px; padding: 5px 10px;
}
.vn-link-accent {
  color: var(--vn-cyan) !important; border-color: rgba(9, 213, 238, 0.5);
  background: rgba(9, 213, 238, 0.1);
}
.vn-license-card {
  background: rgba(9, 213, 238, 0.07); border: 1px solid rgba(9, 213, 238, 0.32);
  border-left: 3px solid var(--vn-cyan); border-radius: 9px; padding: 9px 11px;
  font-size: 11.8px; line-height: 1.45; color: var(--vn-sub);
}
.vn-license-card strong { color: var(--vn-text); }
.vn-license-card a { color: var(--vn-cyan) !important; text-decoration: underline; font-weight: 600; }
.vn-status-box {
  background: var(--vn-bg); border: 1px solid var(--vn-border); border-radius: 9px; padding: 8px 10px;
}
.vn-status-pills { display: flex; flex-wrap: wrap; gap: 6px; margin-bottom: 5px; }
.vn-status-pill {
  display: inline-flex; align-items: center; gap: 5px; font-size: 11px; font-weight: 600;
  border-radius: 999px; padding: 2px 9px;
}
.vn-status-ok { color: var(--vn-green); background: rgba(16, 185, 129, 0.14); border: 1px solid rgba(16, 185, 129, 0.35); }
.vn-status-warn { color: var(--vn-amber); background: rgba(245, 158, 11, 0.14); border: 1px solid rgba(245, 158, 11, 0.35); }
.vn-dot { width: 6px; height: 6px; border-radius: 50%; background: currentColor; display: inline-block; }
.vn-status-note { font-size: 11px; color: var(--vn-sub); font-family: ui-monospace, SFMono-Regular, Menlo, monospace; }
.vn-status-note code { color: var(--vn-cyan); background: transparent; }
.vn-step-label {
  font-size: 11.5px; font-weight: 700; color: var(--vn-text); margin: 4px 0 2px;
}
.vn-step-sub { font-size: 11px; color: var(--vn-sub); margin-bottom: 4px; }
.vn-hud-host, .vn-hud-host .prose, .vn-hud-host .html-container {
  padding: 0 !important; margin: 0 !important; border: none !important; background: transparent !important;
}
.vn-hud-wrap { display: flex; flex-direction: column; gap: 7px; }
.vn-hud-grid { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 8px; }
.vn-metric-card {
  display: flex; flex-direction: column; gap: 4px; min-width: 0; overflow: hidden;
  background: var(--vn-card); border: 1px solid var(--vn-border); border-radius: 11px; padding: 9px 10px;
}
.vn-metric-top {
  display: flex; align-items: center; justify-content: space-between; gap: 4px; min-width: 0;
  font-size: 9.5px; font-weight: 700; color: var(--vn-sub); letter-spacing: 0;
}
.vn-metric-title { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.vn-metric-top-right { display: inline-flex; align-items: center; gap: 4px; flex-shrink: 0; }
.vn-card-badge {
  font-size: 8.5px; font-weight: 700; font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  padding: 1.5px 5px; border-radius: 999px; line-height: 1.2; white-space: nowrap;
}
.vn-badge-cyan { color: var(--vn-cyan); background: rgba(9, 213, 238, 0.14); }
.vn-badge-blue { color: #54a6ff; background: rgba(37, 132, 255, 0.16); }
.vn-badge-green { color: #22d397; background: rgba(16, 185, 129, 0.15); }
.vn-badge-violet { color: #aa85ff; background: rgba(120, 68, 255, 0.18); }
.vn-metric-val {
  font-size: 19px; font-weight: 700; color: var(--vn-text); line-height: 1.18; margin: 1px 0;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace; white-space: nowrap;
  overflow: hidden; text-overflow: ellipsis;
}
.vn-metric-primary {
  font-size: 9.5px; font-weight: 600; line-height: 1.25; letter-spacing: -0.02em;
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace; white-space: nowrap;
  overflow: hidden; text-overflow: ellipsis;
}
.vn-accent-cyan { color: var(--vn-cyan); }
.vn-accent-blue { color: #54a6ff; }
.vn-accent-green { color: #22d397; }
.vn-accent-violet { color: #aa85ff; }
.vn-metric-divider {
  height: 1px; width: 100%; background: rgba(43, 61, 94, 0.68); margin: 2px 0 1px;
}
.vn-metric-sys {
  font-size: 9.2px; font-weight: 500; color: var(--vn-sub); opacity: 0.9; line-height: 1.25;
  letter-spacing: -0.02em; font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
}
.vn-dot-cyan, .vn-dot-blue, .vn-dot-green, .vn-dot-violet {
  width: 6px; height: 6px; border-radius: 50%; display: inline-block; flex-shrink: 0;
}
.vn-dot-cyan { background: var(--vn-cyan); }
.vn-dot-blue { background: var(--vn-blue); }
.vn-dot-green { background: var(--vn-green); }
.vn-dot-violet { background: var(--vn-violet); }
.vn-hud-strip {
  display: flex; align-items: center; justify-content: space-between; flex-wrap: wrap; gap: 8px;
  background: var(--vn-card); border: 1px solid var(--vn-border); border-radius: 8px;
  padding: 5px 10px; font-size: 11px; color: var(--vn-sub);
  font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
}
.vn-strip-cyan { color: var(--vn-cyan); font-weight: 600; }
@media (max-width: 960px) { .vn-hud-grid { grid-template-columns: repeat(2, minmax(0, 1fr)); } }
"""

DARK_BOOT_JS = """
() => {
  document.documentElement.classList.add('dark');
  document.body.classList.add('dark');
}
"""


def _is_gradio_v6_or_newer() -> bool:
    try:
        return int(gr.__version__.split(".")[0]) >= 6
    except Exception:
        return False


def _make_studio_theme() -> gr.themes.Base:
    return gr.themes.Base(
        primary_hue="cyan",
        secondary_hue="blue",
        neutral_hue="slate",
    ).set(
        body_background_fill="#0b1220",
        body_background_fill_dark="#0b1220",
        block_background_fill="#131d30",
        block_background_fill_dark="#131d30",
        block_border_color="#2b3d5e",
        block_border_color_dark="#2b3d5e",
        input_background_fill="#0b1220",
        input_background_fill_dark="#0b1220",
        body_text_color="#f4f7fc",
        body_text_color_dark="#f4f7fc",
        body_text_color_subdued="#a2b2cc",
        body_text_color_subdued_dark="#a2b2cc",
    )


def build_studio_app() -> gr.Blocks:
    capture_ui_shell_baseline_mb()
    prewarm_lang = os.environ.get("VOXNEXUS_PREWARM_SAMPLE", "").strip().lower()
    init_lang = "en" if prewarm_lang == "en" else "zh"
    init_audio: Optional[str] = None
    init_hud = render_telemetry_hud(None, lang=init_lang, mode="streaming", threads=2)
    init_transcript = ""

    if prewarm_lang in ("zh", "en") and resolve_model_dir(prewarm_lang) is not None:
        sample_p = find_asset_file(LANG_SPECS[prewarm_lang]["sample_name"])
        if sample_p is not None:
            init_audio = str(sample_p)
            init_hud, init_transcript = run_recognition(str(sample_p), prewarm_lang, "streaming", 2)

    blocks_kwargs: Dict[str, Any] = {"title": "VoxNexus OpenASR — Self-Hosted Web Studio"}
    if not _is_gradio_v6_or_newer():
        blocks_kwargs.update(
            {
                "theme": _make_studio_theme(),
                "css": STUDIO_CSS,
                "js": DARK_BOOT_JS,
            }
        )

    tb_params = inspect.signature(gr.Textbox.__init__).parameters
    tb_copy_kwargs: Dict[str, Any] = {}
    if "buttons" in tb_params:
        tb_copy_kwargs["buttons"] = ["copy"]
    elif "show_copy_button" in tb_params:
        tb_copy_kwargs["show_copy_button"] = True

    with gr.Blocks(**blocks_kwargs) as demo:
        gr.HTML(render_header_html())

        with gr.Row(equal_height=False):
            # Left Column: Collapsible / Prominent 4-Way Model Setup & Commercial License Panel
            with gr.Column(scale=4):
                with gr.Accordion(
                    "Model Setup & Commercial License (4-Way Local & Gated Import)",
                    open=True,
                ):
                    gr.HTML(
                        f"""
                        <div class="vn-license-card">
                          <strong>Evaluation vs. Commercial Registration:</strong> Free for evaluation,
                          academic research, and non-commercial use. Before commercial deployment, complete
                          instant registration at
                          <a href="{URL_COMMERCIAL_REGISTER}" target="_blank" rel="noopener">voxnexus.ai/community-license/register</a>.
                          Unlock single-file <code>.zip</code> weights on Hugging Face:
                          <a href="{URL_HF_ZH}" target="_blank" rel="noopener">ZH-28M (29.51 MiB)</a> ·
                          <a href="{URL_HF_EN}" target="_blank" rel="noopener">EN-24M (24.50 MiB)</a>.
                        </div>
                        """
                    )

                    status_html = gr.HTML(render_model_status_html())

                    gr.HTML(
                        '<div class="vn-step-label">1. Upload .zip Archive in Browser (Recommended · No Server Token)</div>'
                        '<div class="vn-step-sub">Upload VoxNexus-ASR-zh-mnn.zip or VoxNexus-ASR-en-mnn.zip directly from your laptop.</div>'
                    )
                    zip_upload = gr.File(
                        label="Upload VoxNexus-ASR-{zh,en}-mnn.zip",
                        file_types=[".zip"],
                        type="filepath",
                        height=132,
                    )

                    gr.HTML(
                        '<div class="vn-step-label">2. Download Directly with HF_TOKEN (HTTPS Auto-Extract)</div>'
                        '<div class="vn-step-sub">Requires gated access unlocked once on huggingface.co/voxnexusai.</div>'
                    )
                    hf_token_box = gr.Textbox(
                        label="Hugging Face Read Token (HF_TOKEN)",
                        placeholder="hf_xxxxxxxxxxxxxxxxxxxxxxxx (Read-scoped token)",
                        type="password",
                        show_label=False,
                    )
                    with gr.Row():
                        dl_zh_btn = gr.Button("Download ZH-28M", size="sm", variant="secondary")
                        dl_en_btn = gr.Button("Download EN-24M", size="sm", variant="secondary")

                    gr.HTML(
                        '<div class="vn-step-label">3 &amp; 4. Mounted Volume (VOXNEXUS_MODELS_DIR) or Local Folder Scan</div>'
                        '<div class="vn-step-sub">Air-gapped Docker mounts /models/{zh,en} or ./models/{zh,en} automatically.</div>'
                    )
                    with gr.Row():
                        local_dir_box = gr.Textbox(
                            placeholder="Optional local model folder path",
                            lines=1,
                            max_lines=1,
                            show_label=False,
                            scale=3,
                        )
                        scan_btn = gr.Button("Scan Models", size="sm", variant="secondary", scale=1)

            # Right Column: Speech Recognition Workspace & 4-Metric Telemetry HUD
            with gr.Column(scale=8):
                with gr.Row():
                    lang_radio = gr.Radio(
                        choices=[
                            ("Chinese (ZH-28M)", "zh"),
                            ("English (EN-24M)", "en"),
                        ],
                        value=init_lang,
                        label="Language Model",
                        scale=4,
                    )
                    mode_radio = gr.Radio(
                        choices=[
                            ("Streaming (60 ms)", "streaming"),
                            ("Offline File", "offline"),
                        ],
                        value="streaming",
                        label="Recognition Mode",
                        scale=4,
                    )
                    threads_radio = gr.Radio(
                        choices=[("1T", 1), ("2T", 2), ("4T", 4)],
                        value=2,
                        label="CPU Threads",
                        scale=3,
                    )

                audio_in = gr.Audio(
                    sources=["microphone", "upload"],
                    type="filepath",
                    value=init_audio,
                    label="Microphone or Audio File Input (16 kHz Mono + MIT Silero VAD)",
                )

                with gr.Row():
                    sample_zh_btn = gr.Button("4.0s Chinese Sample", size="sm", variant="secondary")
                    sample_en_btn = gr.Button("4.0s English Sample", size="sm", variant="secondary")
                    transcribe_btn = gr.Button("Transcribe Audio", size="sm", variant="primary")

                hud_out = gr.HTML(init_hud, elem_classes=["vn-hud-host"])

                transcript_out = gr.Textbox(
                    value=init_transcript,
                    label="Transcript Output (100% Local On-Server / On-Workstation Inference)",
                    placeholder="Click '4.0s Chinese Sample', '4.0s English Sample', or record from your microphone...",
                    lines=4,
                    max_lines=8,
                    **tb_copy_kwargs,
                )

        # Event wiring
        zip_upload.upload(
            fn=on_upload_model_zip,
            inputs=[zip_upload, lang_radio],
            outputs=[status_html, lang_radio],
        ).then(
            fn=on_idle_config_switch,
            inputs=[lang_radio, mode_radio, threads_radio],
            outputs=[hud_out],
        )
        dl_zh_btn.click(
            fn=lambda tok: on_download_hf_model("zh", tok),
            inputs=[hf_token_box],
            outputs=[status_html],
        ).then(
            fn=on_idle_config_switch,
            inputs=[lang_radio, mode_radio, threads_radio],
            outputs=[hud_out],
        )
        dl_en_btn.click(
            fn=lambda tok: on_download_hf_model("en", tok),
            inputs=[hf_token_box],
            outputs=[status_html],
        ).then(
            fn=on_idle_config_switch,
            inputs=[lang_radio, mode_radio, threads_radio],
            outputs=[hud_out],
        )
        scan_btn.click(
            fn=on_scan_local_models,
            inputs=[local_dir_box],
            outputs=[status_html],
        ).then(
            fn=on_idle_config_switch,
            inputs=[lang_radio, mode_radio, threads_radio],
            outputs=[hud_out],
        )

        # Idle reset when user switches language, threads, or recognition mode
        lang_radio.input(
            fn=on_idle_config_switch,
            inputs=[lang_radio, mode_radio, threads_radio],
            outputs=[hud_out],
        )
        threads_radio.input(
            fn=on_idle_config_switch,
            inputs=[lang_radio, mode_radio, threads_radio],
            outputs=[hud_out],
        )
        mode_radio.input(
            fn=on_idle_config_switch,
            inputs=[lang_radio, mode_radio, threads_radio],
            outputs=[hud_out],
        )

        # Option B Config Lock: locks config radios & action buttons during decode, unlocks in finally
        transcribe_btn.click(
            fn=stream_transcribe_with_lock,
            inputs=[audio_in, lang_radio, mode_radio, threads_radio],
            outputs=[
                hud_out,
                transcript_out,
                lang_radio,
                mode_radio,
                threads_radio,
                sample_zh_btn,
                sample_en_btn,
                transcribe_btn,
            ],
        )
        def _on_sample_zh_click(mode: str, th: int) -> Iterator[Tuple[Any, ...]]:
            yield from stream_sample_with_lock("zh", mode, th)

        def _on_sample_en_click(mode: str, th: int) -> Iterator[Tuple[Any, ...]]:
            yield from stream_sample_with_lock("en", mode, th)

        sample_zh_btn.click(
            fn=_on_sample_zh_click,
            inputs=[mode_radio, threads_radio],
            outputs=[
                audio_in,
                lang_radio,
                hud_out,
                transcript_out,
                mode_radio,
                threads_radio,
                sample_zh_btn,
                sample_en_btn,
                transcribe_btn,
            ],
        )
        sample_en_btn.click(
            fn=_on_sample_en_click,
            inputs=[mode_radio, threads_radio],
            outputs=[
                audio_in,
                lang_radio,
                hud_out,
                transcript_out,
                mode_radio,
                threads_radio,
                sample_zh_btn,
                sample_en_btn,
                transcribe_btn,
            ],
        )

    return demo


def main() -> None:
    parser = argparse.ArgumentParser(description="VoxNexus OpenASR — Self-Hosted Web Studio")
    parser.add_argument(
        "--host",
        default=os.environ.get("VOXNEXUS_HOST", "127.0.0.1"),
        help="Bind address (default: 127.0.0.1; use 0.0.0.0 inside Docker)",
    )
    parser.add_argument(
        "--port",
        type=int,
        default=int(os.environ.get("VOXNEXUS_PORT", "7860")),
        help="HTTP port (default: 7860)",
    )
    parser.add_argument(
        "--share",
        action="store_true",
        help="Create an ephemeral Gradio share tunnel",
    )
    args = parser.parse_args()

    # Optional headless startup HF_TOKEN bootstrap for container deployments
    auto_token = os.environ.get("HF_TOKEN", "").strip()
    if auto_token and os.environ.get("VOXNEXUS_AUTO_DOWNLOAD", "0") == "1":
        for lang in ("zh", "en"):
            if resolve_model_dir(lang) is None:
                try:
                    download_gated_zip_with_token(lang, auto_token)
                except Exception as exc:
                    print(f"[VoxNexus Web] Startup download skipped for {lang}: {exc}")

    app = build_studio_app()
    launch_kwargs: Dict[str, Any] = {
        "server_name": args.host,
        "server_port": args.port,
        "share": args.share,
        "show_error": True,
    }
    if _is_gradio_v6_or_newer():
        launch_kwargs.update(
            {
                "theme": _make_studio_theme(),
                "css": STUDIO_CSS,
                "js": DARK_BOOT_JS,
            }
        )
    app.queue(default_concurrency_limit=2).launch(**launch_kwargs)


if __name__ == "__main__":
    main()
