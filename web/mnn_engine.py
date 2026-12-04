#!/usr/bin/env python3
# Copyright (c) 2026 VoxNexus
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
"""Pure-Python ctypes wrapper for the VoxNexus-sherpa-mnn C API.

Supports Linux (x86_64, arm64) via libsherpa-mnn-c-api.so and macOS
(arm64, x86_64) via libsherpa-mnn-c-api.dylib, preloading companion
libMNN.{so,dylib} with RTLD_GLOBAL.

Provides:
  - MIT Silero VAD speech segmentation (SherpaMnnVoiceActivityDetector)
  - 60 ms chunked streaming transducer recognition (SherpaMnnOnlineRecognizer)
  - Whole-segment offline WAV recognition sharing the same .mnn weights
  - Real-time telemetry: RTF, First-Token Latency (TTFT ms), Cold Load ms,
    and process RSS/PSS memory footprint MB.
"""

from __future__ import annotations

import ctypes
from ctypes import (
    POINTER,
    Structure,
    byref,
    c_char_p,
    c_float,
    c_int,
    c_int32,
    c_size_t,
    c_uint32,
    c_uint64,
    c_void_p,
)
import hashlib
import os
from pathlib import Path
import platform
import resource
import struct
import sys
import tarfile
import threading
import time
from typing import Any, Dict, List, Optional, Tuple
import urllib.request

import numpy as np

RELEASE_VERSION = os.environ.get("VOXNEXUS_SHERPA_MNN_VERSION", "v0.1.0")
RELEASE_BASE_URL = os.environ.get(
    "VOXNEXUS_RELEASE_BASE_URL",
    f"https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn/releases/download/{RELEASE_VERSION}",
)

KNOWN_SDK_SHA256: Dict[str, str] = {
    "VoxNexus-sherpa-mnn-v0.1.0-linux-x64.tar.gz": (
        "7bd45dc5b891d9d2a6b02f5c53b75f1cd1ee3ca1d339eada5102e92b43b65eca"
    ),
    "VoxNexus-sherpa-mnn-v0.1.0-linux-arm64.tar.gz": (
        "61747e2e771f19a44e58c4aa61512e641175788afe44df433fd106d9a534a570"
    ),
    "VoxNexus-sherpa-mnn-v0.1.0-macos-arm64.tar.gz": (
        "d2b132e447e3db0b4bdd1241ca8170ccdc38c1d3b7b00767e9f2d60bba81c719"
    ),
    "VoxNexus-sherpa-mnn-v0.1.0-macos-x64.tar.gz": (
        "3a7e83b3788c4032483545c3adaec426a8a20ae0574411ba0be37e2daa27ba7f"
    ),
}


# =====================================================================
# C API Structures matching sherpa-mnn/c-api/c-api.h
# =====================================================================

class SherpaMnnOnlineTransducerModelConfig(Structure):
    _fields_ = [
        ("encoder", c_char_p),
        ("decoder", c_char_p),
        ("joiner", c_char_p),
    ]


class SherpaMnnOnlineParaformerModelConfig(Structure):
    _fields_ = [
        ("encoder", c_char_p),
        ("decoder", c_char_p),
    ]


class SherpaMnnOnlineZipformer2CtcModelConfig(Structure):
    _fields_ = [
        ("model", c_char_p),
    ]


class SherpaMnnOnlineModelConfig(Structure):
    _fields_ = [
        ("transducer", SherpaMnnOnlineTransducerModelConfig),
        ("paraformer", SherpaMnnOnlineParaformerModelConfig),
        ("zipformer2_ctc", SherpaMnnOnlineZipformer2CtcModelConfig),
        ("tokens", c_char_p),
        ("num_threads", c_int32),
        ("provider", c_char_p),
        ("debug", c_int32),
        ("model_type", c_char_p),
        ("modeling_unit", c_char_p),
        ("bpe_vocab", c_char_p),
        ("tokens_buf", c_char_p),
        ("tokens_buf_size", c_int32),
    ]


class SherpaMnnFeatureConfig(Structure):
    _fields_ = [
        ("sample_rate", c_int32),
        ("feature_dim", c_int32),
    ]


class SherpaMnnOnlineCtcFstDecoderConfig(Structure):
    _fields_ = [
        ("graph", c_char_p),
        ("max_active", c_int32),
    ]


class SherpaMnnOnlineRecognizerConfig(Structure):
    _fields_ = [
        ("feat_config", SherpaMnnFeatureConfig),
        ("model_config", SherpaMnnOnlineModelConfig),
        ("decoding_method", c_char_p),
        ("max_active_paths", c_int32),
        ("enable_endpoint", c_int32),
        ("rule1_min_trailing_silence", c_float),
        ("rule2_min_trailing_silence", c_float),
        ("rule3_min_utterance_length", c_float),
        ("hotwords_file", c_char_p),
        ("hotwords_score", c_float),
        ("ctc_fst_decoder_config", SherpaMnnOnlineCtcFstDecoderConfig),
        ("rule_fsts", c_char_p),
        ("rule_fars", c_char_p),
        ("blank_penalty", c_float),
        ("hotwords_buf", c_char_p),
        ("hotwords_buf_size", c_int32),
    ]


class SherpaMnnOnlineRecognizerResult(Structure):
    _fields_ = [
        ("text", c_char_p),
        ("tokens", c_char_p),
        ("tokens_arr", c_void_p),
        ("timestamps", POINTER(c_float)),
        ("count", c_int32),
        ("json", c_char_p),
    ]


class SherpaMnnSileroVadModelConfig(Structure):
    _fields_ = [
        ("model", c_char_p),
        ("threshold", c_float),
        ("min_silence_duration", c_float),
        ("min_speech_duration", c_float),
        ("window_size", c_int),
        ("max_speech_duration", c_float),
    ]


class SherpaMnnVadModelConfig(Structure):
    _fields_ = [
        ("silero_vad", SherpaMnnSileroVadModelConfig),
        ("sample_rate", c_int32),
        ("num_threads", c_int32),
        ("provider", c_char_p),
        ("debug", c_int32),
    ]


class SherpaMnnSpeechSegment(Structure):
    _fields_ = [
        ("start", c_int32),
        ("samples", POINTER(c_float)),
        ("n", c_int32),
    ]


# =====================================================================
# Platform Detection, Memory Telemetry & Dynamic Library Loader
# =====================================================================

_LIB_LOCK = threading.Lock()
_C_API_LIB: Optional[ctypes.CDLL] = None
_DARWIN_LIBC: Optional[ctypes.CDLL] = None
_TELEMETRY_LOCK = threading.Lock()
_UI_SHELL_MB: Optional[float] = None
_EVER_LOADED_ENGINE: bool = False
_ACTIVE_ENGINES: int = 0
_MNN_POOL_WARMED: bool = False


def _get_darwin_libc() -> Optional[ctypes.CDLL]:
    """Binds macOS libSystem.B.dylib Mach & rusage symbols on Darwin."""
    global _DARWIN_LIBC
    if sys.platform != "darwin":
        return None
    if _DARWIN_LIBC is not None:
        return _DARWIN_LIBC
    with _LIB_LOCK:
        if _DARWIN_LIBC is not None:
            return _DARWIN_LIBC
        libc = ctypes.CDLL("/usr/lib/libSystem.B.dylib")
        libc.mach_host_self.argtypes = []
        libc.mach_host_self.restype = c_uint32
        libc.mach_task_self.argtypes = []
        libc.mach_task_self.restype = c_uint32
        libc.mach_port_deallocate.argtypes = [c_uint32, c_uint32]
        libc.mach_port_deallocate.restype = c_int
        libc.host_statistics.argtypes = [c_uint32, c_int, c_void_p, POINTER(c_uint32)]
        libc.host_statistics.restype = c_int
        libc.host_statistics64.argtypes = [c_uint32, c_int, c_void_p, POINTER(c_uint32)]
        libc.host_statistics64.restype = c_int
        libc.proc_pid_rusage.argtypes = [c_int, c_int, c_void_p]
        libc.proc_pid_rusage.restype = c_int
        libc.sysctlbyname.argtypes = [c_char_p, c_void_p, POINTER(c_size_t), c_void_p, c_size_t]
        libc.sysctlbyname.restype = c_int
        _DARWIN_LIBC = libc
        return libc


def detect_host_platform() -> str:
    override = os.environ.get("VOXNEXUS_PLATFORM", "").strip()
    if override:
        return override
    sys_name = platform.system().lower()
    mach = platform.machine().lower()
    if sys_name == "linux":
        if mach in ("x86_64", "amd64"):
            return "linux-x64"
        if mach in ("aarch64", "arm64"):
            return "linux-arm64"
    elif sys_name == "darwin":
        if mach in ("arm64", "aarch64"):
            return "macos-arm64"
        if mach == "x86_64":
            return "macos-x64"
    raise RuntimeError(f"Unsupported OS/arch combination: {sys_name}/{mach}")


def effective_logical_cores() -> Tuple[float, str]:
    """Returns (effective_cores, quota_source) honoring Linux cgroup v2/v1 CPU quotas."""
    host_cores = float(max(1, os.cpu_count() or 1))
    cg2_max = Path("/sys/fs/cgroup/cpu.max")
    if cg2_max.is_file():
        try:
            parts = cg2_max.read_text(encoding="utf-8", errors="ignore").strip().split()
            if len(parts) >= 2 and parts[0] != "max":
                quota = float(parts[0])
                period = float(parts[1])
                if quota > 0.0 and period > 0.0:
                    return min(host_cores, max(0.1, quota / period)), "cgroup_v2"
        except Exception:
            pass

    cg1_quota = Path("/sys/fs/cgroup/cpu/cpu.cfs_quota_us")
    cg1_period = Path("/sys/fs/cgroup/cpu/cpu.cfs_period_us")
    if cg1_quota.is_file() and cg1_period.is_file():
        try:
            q_us = float(cg1_quota.read_text(encoding="utf-8", errors="ignore").strip())
            p_us = float(cg1_period.read_text(encoding="utf-8", errors="ignore").strip())
            if q_us > 0.0 and p_us > 0.0:
                return min(host_cores, max(0.1, q_us / p_us)), "cgroup_v1"
        except Exception:
            pass

    return host_cores, "host"


def read_process_memory_mb() -> float:
    """Returns current process physical memory in MB (Linux PSS/VmRSS or macOS ri_phys_footprint)."""
    smaps_rollup = Path("/proc/self/smaps_rollup")
    if smaps_rollup.is_file():
        try:
            pss_kb: Optional[float] = None
            rss_kb: Optional[float] = None
            for line in smaps_rollup.read_text(encoding="utf-8", errors="ignore").splitlines():
                if line.startswith("Pss:"):
                    pss_kb = float(line.split()[1])
                elif line.startswith("Rss:"):
                    rss_kb = float(line.split()[1])
            chosen = pss_kb if pss_kb is not None else rss_kb
            if chosen is not None and chosen > 0:
                return round(chosen / 1024.0, 2)
        except Exception:
            pass

    proc_status = Path("/proc/self/status")
    if proc_status.is_file():
        try:
            for line in proc_status.read_text(encoding="utf-8", errors="ignore").splitlines():
                if line.startswith("VmRSS:"):
                    return round(float(line.split()[1]) / 1024.0, 2)
        except Exception:
            pass

    if sys.platform == "darwin":
        libc = _get_darwin_libc()
        if libc is not None:
            try:
                buf = ctypes.create_string_buffer(512)
                if libc.proc_pid_rusage(os.getpid(), 4, buf) == 0:
                    phys_bytes = struct.unpack_from("<Q", buf.raw, 72)[0]
                    if phys_bytes > 0:
                        return round(phys_bytes / (1024.0 * 1024.0), 2)
            except Exception:
                pass

    rss = float(resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
    if sys.platform == "darwin":
        return round(rss / (1024.0 * 1024.0), 2)
    return round(rss / 1024.0, 2)


def capture_ui_shell_baseline_mb() -> float:
    """Captures host UI/runtime shell memory baseline before any .mnn model is loaded."""
    global _UI_SHELL_MB
    now_mb = read_process_memory_mb()
    with _TELEMETRY_LOCK:
        if not _EVER_LOADED_ENGINE and _ACTIVE_ENGINES == 0:
            _UI_SHELL_MB = now_mb
        elif _UI_SHELL_MB is None:
            _UI_SHELL_MB = now_mb
        return float(_UI_SHELL_MB)


def active_engine_count() -> int:
    with _TELEMETRY_LOCK:
        return int(_ACTIVE_ENGINES)


def read_memory_breakdown() -> Dict[str, Any]:
    """Splits current process footprint into isolated ASR MB vs UI/Python shell MB."""
    global _UI_SHELL_MB
    total_mb = read_process_memory_mb()
    with _TELEMETRY_LOCK:
        loaded = _ACTIVE_ENGINES > 0
        if not _EVER_LOADED_ENGINE and not loaded:
            _UI_SHELL_MB = total_mb
            shell_mb = total_mb
        elif _UI_SHELL_MB is not None:
            shell_mb = min(_UI_SHELL_MB, total_mb)
        else:
            shell_mb = total_mb if not loaded else 0.0
        asr_mb = max(0.0, total_mb - shell_mb) if loaded else 0.0
    return {
        "asr_mem_mb": round(asr_mb, 2),
        "ui_shell_mb": round(shell_mb, 1),
        "process_mem_mb": round(total_mb, 1),
        "engine_loaded": loaded,
    }


def read_system_memory_gb(asr_mem_mb: float = 0.0) -> Tuple[float, float]:
    """Returns (sys_other_used_gb, sys_total_gb) for Linux cgroup/host or macOS VM."""
    raw_used_gb = 0.0
    raw_total_gb = 0.0

    meminfo = Path("/proc/meminfo")
    if meminfo.is_file():
        try:
            kv: Dict[str, int] = {}
            for line in meminfo.read_text(encoding="utf-8", errors="ignore").splitlines():
                parts = line.split()
                if len(parts) >= 2:
                    key = parts[0].rstrip(":")
                    if parts[1].isdigit():
                        kv[key] = int(parts[1])
            total_kb = kv.get("MemTotal", 0)
            avail_kb = kv.get(
                "MemAvailable",
                kv.get("MemFree", 0) + kv.get("Buffers", 0) + kv.get("Cached", 0),
            )
            host_total_b = total_kb * 1024
            host_used_b = max(0, (total_kb - avail_kb) * 1024)
            raw_total_gb = host_total_b / (1024.0 ** 3)
            raw_used_gb = host_used_b / (1024.0 ** 3)

            cg2_max = Path("/sys/fs/cgroup/memory.max")
            cg2_cur = Path("/sys/fs/cgroup/memory.current")
            if cg2_max.is_file() and cg2_cur.is_file():
                max_txt = cg2_max.read_text(encoding="utf-8", errors="ignore").strip()
                if max_txt.isdigit():
                    cg_lim = int(max_txt)
                    if 0 < cg_lim < host_total_b:
                        cg_used = int(cg2_cur.read_text(encoding="utf-8", errors="ignore").strip())
                        raw_total_gb = cg_lim / (1024.0 ** 3)
                        raw_used_gb = min(raw_total_gb, max(0.0, cg_used / (1024.0 ** 3)))
            else:
                cg1_max = Path("/sys/fs/cgroup/memory/memory.limit_in_bytes")
                cg1_cur = Path("/sys/fs/cgroup/memory/memory.usage_in_bytes")
                if cg1_max.is_file() and cg1_cur.is_file():
                    cg_lim = int(cg1_max.read_text(encoding="utf-8", errors="ignore").strip())
                    if 0 < cg_lim < host_total_b:
                        cg_used = int(cg1_cur.read_text(encoding="utf-8", errors="ignore").strip())
                        raw_total_gb = cg_lim / (1024.0 ** 3)
                        raw_used_gb = min(raw_total_gb, max(0.0, cg_used / (1024.0 ** 3)))
        except Exception:
            pass
    elif sys.platform == "darwin":
        libc = _get_darwin_libc()
        if libc is not None:
            try:
                memsize = c_uint64(0)
                sz = c_size_t(ctypes.sizeof(memsize))
                if libc.sysctlbyname(b"hw.memsize", byref(memsize), byref(sz), None, c_size_t(0)) == 0:
                    raw_total_gb = memsize.value / (1024.0 ** 3)
                host = libc.mach_host_self()
                try:
                    # vm_statistics64 (#pragma pack(4), 38 uint32 words):
                    # free=0, active=1, inactive=2, wire=3, purgeable=22, compressor=32, internal=35
                    vm = (c_uint32 * 38)()
                    cnt = c_uint32(38)
                    if libc.host_statistics64(host, 4, vm, byref(cnt)) == 0:
                        page_sz = int(os.sysconf("SC_PAGE_SIZE"))
                        wire_p = int(vm[3])
                        purge_p = int(vm[22])
                        comp_p = int(vm[32])
                        internal_p = int(vm[35])
                        if internal_p > 0:
                            used_pages = max(0, internal_p - purge_p) + wire_p + comp_p
                        else:
                            used_pages = int(vm[1]) + wire_p + comp_p
                        raw_used_gb = (used_pages * page_sz) / (1024.0 ** 3)
                        if raw_total_gb > 0.0:
                            raw_used_gb = min(raw_total_gb, max(0.0, raw_used_gb))
                finally:
                    libc.mach_port_deallocate(libc.mach_task_self(), host)
            except Exception:
                pass

    sys_other_gb = max(0.0, raw_used_gb - max(0.0, asr_mem_mb) / 1024.0)
    return round(sys_other_gb, 2), round(raw_total_gb, 2)


def _read_raw_cpu_snapshot() -> Dict[str, Any]:
    """Reads monotonic ns, process CPU ns, and host/container CPU counters."""
    eff_cores, quota_src = effective_logical_cores()
    wall_ns = time.perf_counter_ns()
    proc_ns = time.process_time_ns()
    snap: Dict[str, Any] = {
        "wall_ns": wall_ns,
        "proc_ns": proc_ns,
        "eff_cores": eff_cores,
        "quota_src": quota_src,
        "kind": "none",
    }

    if quota_src == "cgroup_v2":
        cg_stat = Path("/sys/fs/cgroup/cpu.stat")
        if cg_stat.is_file():
            try:
                for line in cg_stat.read_text(encoding="utf-8", errors="ignore").splitlines():
                    if line.startswith("usage_usec "):
                        snap["kind"] = "cgroup_ns"
                        snap["cg_ns"] = int(line.split()[1]) * 1000
                        return snap
            except Exception:
                pass
    elif quota_src == "cgroup_v1":
        for p_str in ("/sys/fs/cgroup/cpu/cpuacct.usage", "/sys/fs/cgroup/cpuacct/cpuacct.usage"):
            cg_acct = Path(p_str)
            if cg_acct.is_file():
                try:
                    snap["kind"] = "cgroup_ns"
                    snap["cg_ns"] = int(cg_acct.read_text(encoding="utf-8", errors="ignore").strip())
                    return snap
                except Exception:
                    pass

    proc_stat = Path("/proc/stat")
    if proc_stat.is_file():
        try:
            first = proc_stat.read_text(encoding="utf-8", errors="ignore").splitlines()[0]
            vals = [int(x) for x in first.split()[1:]]
            if len(vals) >= 4:
                idle_all = vals[3] + (vals[4] if len(vals) > 4 else 0)
                total = sum(vals)
                snap["kind"] = "ticks"
                snap["busy"] = max(0, total - idle_all)
                snap["total"] = total
                return snap
        except Exception:
            pass

    if sys.platform == "darwin":
        libc = _get_darwin_libc()
        if libc is not None:
            try:
                host = libc.mach_host_self()
                try:
                    ticks = (c_uint32 * 4)()
                    cnt = c_uint32(4)
                    if libc.host_statistics(host, 3, ticks, byref(cnt)) == 0:
                        snap["kind"] = "darwin_ticks"
                        snap["ticks"] = (int(ticks[0]), int(ticks[1]), int(ticks[2]), int(ticks[3]))
                        return snap
                finally:
                    libc.mach_port_deallocate(libc.mach_task_self(), host)
            except Exception:
                pass

    return snap


def _compute_sys_other_from_snapshots(
    prev: Dict[str, Any],
    curr: Dict[str, Any],
    override_proc_pct: Optional[float] = None,
) -> Optional[float]:
    eff_cores = max(0.1, float(curr.get("eff_cores", 1.0)))
    dt_wall = curr["wall_ns"] - prev["wall_ns"]
    if dt_wall <= 0:
        return None
    dt_proc = max(0, curr["proc_ns"] - prev["proc_ns"])
    proc_pct = (
        override_proc_pct
        if override_proc_pct is not None
        else min(100.0, max(0.0, (dt_proc / (dt_wall * eff_cores)) * 100.0))
    )

    kind = curr.get("kind")
    if kind != prev.get("kind"):
        return None

    total_pct: Optional[float] = None
    if kind == "cgroup_ns":
        d_cg = max(0, int(curr["cg_ns"]) - int(prev["cg_ns"]))
        total_pct = min(100.0, max(0.0, (d_cg / (dt_wall * eff_cores)) * 100.0))
    elif kind == "ticks":
        d_tot = int(curr["total"]) - int(prev["total"])
        d_busy = max(0, int(curr["busy"]) - int(prev["busy"]))
        if d_tot > 0:
            total_pct = min(100.0, max(0.0, (d_busy / d_tot) * 100.0))
    elif kind == "darwin_ticks":
        t0 = prev["ticks"]
        t1 = curr["ticks"]
        du = (t1[0] - t0[0]) & 0xFFFFFFFF
        ds = (t1[1] - t0[1]) & 0xFFFFFFFF
        di = (t1[2] - t0[2]) & 0xFFFFFFFF
        dn = (t1[3] - t0[3]) & 0xFFFFFFFF
        d_busy = du + ds + dn
        d_tot = d_busy + di
        if d_tot > 0:
            total_pct = min(100.0, max(0.0, (d_busy / d_tot) * 100.0))

    if total_pct is None:
        return None
    return round(min(100.0, max(0.0, total_pct - proc_pct)), 1)


_PREV_SYS_CPU_SNAP: Dict[str, Any] = _read_raw_cpu_snapshot()
_LAST_SYS_CPU_OTHER_PCT: float = 0.0


def read_system_other_cpu_pct() -> float:
    """Computes System/Container Other CPU % (0-100%) using module-state rolling delta."""
    global _PREV_SYS_CPU_SNAP, _LAST_SYS_CPU_OTHER_PCT
    curr = _read_raw_cpu_snapshot()
    with _TELEMETRY_LOCK:
        dt_wall = curr["wall_ns"] - _PREV_SYS_CPU_SNAP["wall_ns"]
        if dt_wall < 20_000_000:  # < 20 ms: reuse cached reading to avoid 0-tick quantization
            return _LAST_SYS_CPU_OTHER_PCT
        val = _compute_sys_other_from_snapshots(_PREV_SYS_CPU_SNAP, curr)
        if val is not None:
            _PREV_SYS_CPU_SNAP = curr
            _LAST_SYS_CPU_OTHER_PCT = val
        return _LAST_SYS_CPU_OTHER_PCT


def read_idle_telemetry(
    threads: int = 2,
    mode: str = "streaming",
    model_installed: bool = True,
    cold_load_ms: float = 0.0,
) -> Dict[str, Any]:
    """Builds a live Idle telemetry snapshot (no fake 0 RTF/Latency; real live RAM/CPU)."""
    eff_cores, quota_src = effective_logical_cores()
    mem = read_memory_breakdown()
    sys_used_gb, sys_total_gb = read_system_memory_gb(asr_mem_mb=mem["asr_mem_mb"])
    sys_other_cpu = read_system_other_cpu_pct()
    return {
        "has_run_stats": False,
        "mode": "streaming" if mode.lower().startswith("stream") else "offline",
        "threads": max(1, int(threads)),
        "cold_load_ms": round(float(cold_load_ms), 2),
        "model_installed": bool(model_installed),
        "engine_loaded": mem["engine_loaded"],
        "memory_mb": mem["process_mem_mb"],
        "asr_mem_current_mb": round(mem["asr_mem_mb"], 1),
        "asr_mem_avg_mb": 0.0,
        "asr_mem_peak_mb": 0.0,
        "ui_shell_mb": mem["ui_shell_mb"],
        "sys_mem_used_gb": sys_used_gb,
        "sys_mem_total_gb": sys_total_gb,
        "effective_cores": round(eff_cores, 2),
        "logical_cores": max(1, int(round(eff_cores))),
        "is_cgroup_cpu_quota": quota_src != "host",
        "asr_cpu_current_pct": 0.0,
        "asr_cpu_avg_pct": 0.0,
        "asr_cpu_peak_pct": 0.0,
        "sys_cpu_other_pct": sys_other_cpu,
    }


class _InferenceTelemetryTracker:
    """Samples isolated ASR CPU (Avg & >=5ms Peak) and ASR Memory across decode windows."""

    def __init__(self) -> None:
        self.start_snap = _read_raw_cpu_snapshot()
        self.eff_cores = max(0.1, float(self.start_snap["eff_cores"]))
        self.quota_src = str(self.start_snap["quota_src"])
        self.start_wall_ns: int = int(self.start_snap["wall_ns"])
        self.start_proc_ns: int = int(self.start_snap["proc_ns"])
        self.win_wall_ns: int = self.start_wall_ns
        self.win_proc_ns: int = self.start_proc_ns
        self.cpu_peak_pct: float = 0.0

        init_mem = read_memory_breakdown()["asr_mem_mb"]
        self.mem_sum_mb: float = init_mem
        self.mem_count: int = 1
        self.mem_peak_mb: float = init_mem

    def sample_if_due(self, min_window_ns: int = 5_000_000) -> None:
        now_w = time.perf_counter_ns()
        dt_w = now_w - self.win_wall_ns
        if dt_w < min_window_ns:
            return
        now_p = time.process_time_ns()
        dt_p = max(0, now_p - self.win_proc_ns)
        win_pct = min(100.0, max(0.0, (dt_p / (dt_w * self.eff_cores)) * 100.0))
        if win_pct > self.cpu_peak_pct:
            self.cpu_peak_pct = win_pct

        m_mb = read_memory_breakdown()["asr_mem_mb"]
        self.mem_sum_mb += m_mb
        self.mem_count += 1
        if m_mb > self.mem_peak_mb:
            self.mem_peak_mb = m_mb

        self.win_wall_ns = now_w
        self.win_proc_ns = now_p

    def finalize(self) -> Dict[str, Any]:
        global _PREV_SYS_CPU_SNAP, _LAST_SYS_CPU_OTHER_PCT
        end_snap = _read_raw_cpu_snapshot()
        end_w = int(end_snap["wall_ns"])
        end_p = int(end_snap["proc_ns"])

        tail_dt_w = end_w - self.win_wall_ns
        if tail_dt_w >= 2_000_000:
            tail_dt_p = max(0, end_p - self.win_proc_ns)
            tail_pct = min(100.0, max(0.0, (tail_dt_p / (tail_dt_w * self.eff_cores)) * 100.0))
            if tail_pct > self.cpu_peak_pct:
                self.cpu_peak_pct = tail_pct

        end_mem = read_memory_breakdown()
        final_asr_mb = end_mem["asr_mem_mb"]
        self.mem_sum_mb += final_asr_mb
        self.mem_count += 1
        if final_asr_mb > self.mem_peak_mb:
            self.mem_peak_mb = final_asr_mb

        tot_dt_w = max(1, end_w - self.start_wall_ns)
        tot_dt_p = max(0, end_p - self.start_proc_ns)
        avg_cpu = min(100.0, max(0.0, (tot_dt_p / (tot_dt_w * self.eff_cores)) * 100.0))
        peak_cpu = min(100.0, max(self.cpu_peak_pct, avg_cpu))
        avg_mem = self.mem_sum_mb / max(1, self.mem_count)
        peak_mem = max(self.mem_peak_mb, avg_mem)

        sys_other: Optional[float] = None
        if tot_dt_w >= 250_000_000:
            sys_other = _compute_sys_other_from_snapshots(
                self.start_snap, end_snap, override_proc_pct=avg_cpu
            )
        with _TELEMETRY_LOCK:
            if sys_other is not None:
                _PREV_SYS_CPU_SNAP = end_snap
                _LAST_SYS_CPU_OTHER_PCT = sys_other
            else:
                span_ns = end_w - int(_PREV_SYS_CPU_SNAP["wall_ns"])
                if span_ns >= 150_000_000:
                    rolling = _compute_sys_other_from_snapshots(_PREV_SYS_CPU_SNAP, end_snap)
                    if rolling is not None:
                        _PREV_SYS_CPU_SNAP = end_snap
                        _LAST_SYS_CPU_OTHER_PCT = rolling
                elif _LAST_SYS_CPU_OTHER_PCT == 0.0:
                    direct = _compute_sys_other_from_snapshots(
                        self.start_snap, end_snap, override_proc_pct=avg_cpu
                    )
                    if direct is not None:
                        _LAST_SYS_CPU_OTHER_PCT = direct
                sys_other = _LAST_SYS_CPU_OTHER_PCT

        sys_used_gb, sys_total_gb = read_system_memory_gb(asr_mem_mb=final_asr_mb)
        return {
            "has_run_stats": True,
            "engine_loaded": end_mem["engine_loaded"],
            "memory_mb": end_mem["process_mem_mb"],
            "asr_mem_current_mb": round(final_asr_mb, 1),
            "asr_mem_avg_mb": round(avg_mem, 1),
            "asr_mem_peak_mb": round(peak_mem, 1),
            "ui_shell_mb": end_mem["ui_shell_mb"],
            "sys_mem_used_gb": sys_used_gb,
            "sys_mem_total_gb": sys_total_gb,
            "effective_cores": round(self.eff_cores, 2),
            "logical_cores": max(1, int(round(self.eff_cores))),
            "is_cgroup_cpu_quota": self.quota_src != "host",
            "asr_cpu_current_pct": round(avg_cpu, 1),
            "asr_cpu_avg_pct": round(avg_cpu, 1),
            "asr_cpu_peak_pct": round(peak_cpu, 1),
            "sys_cpu_other_pct": round(float(sys_other), 1),
        }


def _clear_elf64_execstack_if_needed(lib_file: Path) -> Path:
    """Clears PF_X on PT_GNU_STACK if set on x86_64 Linux ELF shared libraries."""
    if lib_file.suffix != ".so":
        return lib_file
    try:
        data = bytearray(lib_file.read_bytes())
        if len(data) < 64 or data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
            return lib_file
        e_phoff = struct.unpack_from("<Q", data, 32)[0]
        e_phentsize, e_phnum = struct.unpack_from("<HH", data, 54)
        modified = False
        for idx in range(e_phnum):
            off = e_phoff + idx * e_phentsize
            if off + 8 > len(data):
                break
            p_type, p_flags = struct.unpack_from("<II", data, off)
            if p_type == 0x6474E551 and (p_flags & 0x1):
                struct.pack_into("<I", data, off + 4, p_flags & ~0x1)
                modified = True
        if not modified:
            return lib_file
        try:
            lib_file.write_bytes(data)
            return lib_file
        except OSError:
            patched_dir = (
                Path(os.environ.get("VOXNEXUS_CACHE_DIR", "/tmp/voxnexus_openasr_cache"))
                / "patched_lib"
            )
            patched_dir.mkdir(parents=True, exist_ok=True)
            dst = patched_dir / lib_file.name
            dst.write_bytes(data)
            return dst
    except Exception:
        return lib_file


def _find_c_api_library(search_root: Path, plat: str) -> Optional[Path]:
    if not search_root.exists():
        return None
    ext = "dylib" if plat.startswith("macos-") else "so"
    primary = list(search_root.rglob(f"libsherpa-mnn-c-api.{ext}"))
    if primary:
        return primary[0]
    fallback_ext = "so" if ext == "dylib" else "dylib"
    secondary = list(search_root.rglob(f"libsherpa-mnn-c-api.{fallback_ext}"))
    return secondary[0] if secondary else None


def load_voxnexus_c_api_lib() -> ctypes.CDLL:
    """Loads libMNN.{so,dylib} and libsherpa-mnn-c-api.{so,dylib} with RTLD_GLOBAL."""
    global _C_API_LIB
    with _LIB_LOCK:
        if _C_API_LIB is not None:
            return _C_API_LIB

        plat = detect_host_platform()
        web_dir = Path(__file__).resolve().parent
        cache_root = Path(os.environ.get("VOXNEXUS_CACHE_DIR", "/tmp/voxnexus_openasr_cache"))

        search_dirs: List[Path] = []
        env_rt = os.environ.get("VOXNEXUS_RUNTIME_DIR", "").strip()
        if env_rt:
            search_dirs.append(Path(env_rt))
        search_dirs.append(web_dir / "runtime" / plat)
        search_dirs.append(web_dir / "runtime")
        cache_rt = cache_root / "runtime" / plat
        search_dirs.append(cache_rt)

        c_api_path: Optional[Path] = None
        for candidate_dir in search_dirs:
            found = _find_c_api_library(candidate_dir, plat)
            if found is not None:
                c_api_path = found
                break

        if c_api_path is None:
            tar_name = f"VoxNexus-sherpa-mnn-{RELEASE_VERSION}-{plat}.tar.gz"
            tar_url = f"{RELEASE_BASE_URL}/{tar_name}"
            cache_rt.mkdir(parents=True, exist_ok=True)
            tar_path = cache_rt / tar_name
            urllib.request.urlretrieve(tar_url, str(tar_path))
            expected_sha = KNOWN_SDK_SHA256.get(tar_name)
            if expected_sha:
                actual_sha = hashlib.sha256(tar_path.read_bytes()).hexdigest()
                if actual_sha != expected_sha:
                    tar_path.unlink(missing_ok=True)
                    raise RuntimeError(
                        f"SHA-256 mismatch for {tar_name}: expected {expected_sha}, got {actual_sha}"
                    )
            with tarfile.open(tar_path, "r:gz") as tf:
                tf.extractall(path=cache_rt)
            tar_path.unlink(missing_ok=True)
            c_api_path = _find_c_api_library(cache_rt, plat)
            if c_api_path is None:
                raise FileNotFoundError(
                    f"VoxNexus C API shared library not found after extracting {tar_url}"
                )

        lib_dir = c_api_path.parent
        for mnn_name in ("libMNN.dylib", "libMNN.so"):
            mnn_dep = lib_dir / mnn_name
            if mnn_dep.is_file():
                mnn_dep = _clear_elf64_execstack_if_needed(mnn_dep)
                ctypes.CDLL(str(mnn_dep), mode=ctypes.RTLD_GLOBAL)
                break

        c_api_path = _clear_elf64_execstack_if_needed(c_api_path)
        lib = ctypes.CDLL(str(c_api_path), mode=ctypes.RTLD_GLOBAL)
        _bind_signatures(lib)
        _C_API_LIB = lib
        return lib


def _bind_signatures(lib: ctypes.CDLL) -> None:
    lib.SherpaMnnCreateOnlineRecognizer.argtypes = [POINTER(SherpaMnnOnlineRecognizerConfig)]
    lib.SherpaMnnCreateOnlineRecognizer.restype = c_void_p

    lib.SherpaMnnDestroyOnlineRecognizer.argtypes = [c_void_p]
    lib.SherpaMnnDestroyOnlineRecognizer.restype = None

    lib.SherpaMnnCreateOnlineStream.argtypes = [c_void_p]
    lib.SherpaMnnCreateOnlineStream.restype = c_void_p

    lib.SherpaMnnDestroyOnlineStream.argtypes = [c_void_p]
    lib.SherpaMnnDestroyOnlineStream.restype = None

    lib.SherpaMnnOnlineStreamAcceptWaveform.argtypes = [
        c_void_p,
        c_int32,
        POINTER(c_float),
        c_int32,
    ]
    lib.SherpaMnnOnlineStreamAcceptWaveform.restype = None

    lib.SherpaMnnIsOnlineStreamReady.argtypes = [c_void_p, c_void_p]
    lib.SherpaMnnIsOnlineStreamReady.restype = c_int32

    lib.SherpaMnnDecodeOnlineStream.argtypes = [c_void_p, c_void_p]
    lib.SherpaMnnDecodeOnlineStream.restype = None

    lib.SherpaMnnGetOnlineStreamResult.argtypes = [c_void_p, c_void_p]
    lib.SherpaMnnGetOnlineStreamResult.restype = POINTER(SherpaMnnOnlineRecognizerResult)

    lib.SherpaMnnDestroyOnlineRecognizerResult.argtypes = [POINTER(SherpaMnnOnlineRecognizerResult)]
    lib.SherpaMnnDestroyOnlineRecognizerResult.restype = None

    lib.SherpaMnnOnlineStreamReset.argtypes = [c_void_p, c_void_p]
    lib.SherpaMnnOnlineStreamReset.restype = None

    lib.SherpaMnnOnlineStreamInputFinished.argtypes = [c_void_p]
    lib.SherpaMnnOnlineStreamInputFinished.restype = None

    lib.SherpaMnnOnlineStreamIsEndpoint.argtypes = [c_void_p, c_void_p]
    lib.SherpaMnnOnlineStreamIsEndpoint.restype = c_int32

    # MIT Silero VAD C API
    lib.SherpaMnnCreateVoiceActivityDetector.argtypes = [POINTER(SherpaMnnVadModelConfig), c_float]
    lib.SherpaMnnCreateVoiceActivityDetector.restype = c_void_p

    lib.SherpaMnnDestroyVoiceActivityDetector.argtypes = [c_void_p]
    lib.SherpaMnnDestroyVoiceActivityDetector.restype = None

    lib.SherpaMnnVoiceActivityDetectorAcceptWaveform.argtypes = [
        c_void_p,
        POINTER(c_float),
        c_int32,
    ]
    lib.SherpaMnnVoiceActivityDetectorAcceptWaveform.restype = None

    lib.SherpaMnnVoiceActivityDetectorEmpty.argtypes = [c_void_p]
    lib.SherpaMnnVoiceActivityDetectorEmpty.restype = c_int32

    lib.SherpaMnnVoiceActivityDetectorDetected.argtypes = [c_void_p]
    lib.SherpaMnnVoiceActivityDetectorDetected.restype = c_int32

    lib.SherpaMnnVoiceActivityDetectorFront.argtypes = [c_void_p]
    lib.SherpaMnnVoiceActivityDetectorFront.restype = POINTER(SherpaMnnSpeechSegment)

    lib.SherpaMnnDestroySpeechSegment.argtypes = [POINTER(SherpaMnnSpeechSegment)]
    lib.SherpaMnnDestroySpeechSegment.restype = None

    lib.SherpaMnnVoiceActivityDetectorPop.argtypes = [c_void_p]
    lib.SherpaMnnVoiceActivityDetectorPop.restype = None

    lib.SherpaMnnVoiceActivityDetectorReset.argtypes = [c_void_p]
    lib.SherpaMnnVoiceActivityDetectorReset.restype = None

    lib.SherpaMnnVoiceActivityDetectorFlush.argtypes = [c_void_p]
    lib.SherpaMnnVoiceActivityDetectorFlush.restype = None


# =====================================================================
# High-Level Engine Wrapper (60 ms Streaming + Offline + Silero VAD)
# =====================================================================

def infer_default_blank_penalty(tokens_path: Path) -> float:
    """Selects model-card blank_penalty (0.6 for Chinese UTF-8 tokens, 0.0 for English BPE)."""
    try:
        raw = tokens_path.read_bytes()
    except Exception:
        return 0.0
    multibyte_hits = 0
    idx = 0
    total = len(raw)
    while idx + 2 < total:
        b0 = raw[idx]
        if 0xE4 <= b0 <= 0xE9 and (raw[idx + 1] & 0xC0) == 0x80 and (raw[idx + 2] & 0xC0) == 0x80:
            multibyte_hits += 1
            if multibyte_hits >= 16:
                return 0.6
            idx += 3
            continue
        idx += 1
    return 0.0


class VoxNexusSherpaMnnEngine:
    """Thread-safe C API recognizer wrapper for a single VoxNexus-ASR language bundle."""

    def __init__(
        self,
        model_dir: Path,
        vad_model_path: Optional[Path] = None,
        num_threads: int = 2,
        blank_penalty: Optional[float] = None,
    ) -> None:
        self.lib = load_voxnexus_c_api_lib()
        self.model_dir = Path(model_dir)
        self.vad_model_path = Path(vad_model_path) if vad_model_path else None
        self.num_threads = max(1, int(num_threads))
        self._lock = threading.Lock()

        for req in ("encoder.mnn", "decoder.mnn", "joiner.mnn", "tokens.txt"):
            if not (self.model_dir / req).is_file():
                raise FileNotFoundError(f"Missing required model file: {self.model_dir / req}")

        tokens_file = self.model_dir / "tokens.txt"
        resolved_bp = (
            float(blank_penalty)
            if blank_penalty is not None
            else infer_default_blank_penalty(tokens_file)
        )

        enc_b = str(self.model_dir / "encoder.mnn").encode("utf-8")
        dec_b = str(self.model_dir / "decoder.mnn").encode("utf-8")
        joi_b = str(self.model_dir / "joiner.mnn").encode("utf-8")
        tok_b = str(tokens_file).encode("utf-8")
        prov_b = b"cpu"
        mtype_b = b"zipformer2"
        method_b = b"modified_beam_search"

        self._keepalive = (enc_b, dec_b, joi_b, tok_b, prov_b, mtype_b, method_b)

        cfg = SherpaMnnOnlineRecognizerConfig()
        cfg.feat_config.sample_rate = 16000
        cfg.feat_config.feature_dim = 80
        cfg.model_config.transducer.encoder = enc_b
        cfg.model_config.transducer.decoder = dec_b
        cfg.model_config.transducer.joiner = joi_b
        cfg.model_config.tokens = tok_b
        cfg.model_config.num_threads = self.num_threads
        cfg.model_config.provider = prov_b
        cfg.model_config.debug = 0
        cfg.model_config.model_type = mtype_b
        cfg.decoding_method = method_b
        cfg.max_active_paths = 4
        cfg.blank_penalty = resolved_bp
        cfg.enable_endpoint = 0

        t0_pre_mem = read_process_memory_mb()
        need_pool_warm = False
        with _TELEMETRY_LOCK:
            global _UI_SHELL_MB, _EVER_LOADED_ENGINE, _ACTIVE_ENGINES, _MNN_POOL_WARMED
            if not _EVER_LOADED_ENGINE and _ACTIVE_ENGINES == 0:
                _UI_SHELL_MB = t0_pre_mem if _UI_SHELL_MB is None else min(_UI_SHELL_MB, t0_pre_mem)
            elif _ACTIVE_ENGINES == 0 and _UI_SHELL_MB is not None:
                _UI_SHELL_MB = min(_UI_SHELL_MB, t0_pre_mem)
            if not _MNN_POOL_WARMED:
                need_pool_warm = True
                _MNN_POOL_WARMED = True

        # Pre-size MNN 3.6.2 singleton ThreadPool to >=4 threads after UI baseline capture
        # so runtime 1T <-> 2T <-> 4T switching in a single process is never capped at 2T.
        if need_pool_warm and self.vad_model_path and self.vad_model_path.is_file():
            warm_vad = self._create_vad(num_threads=max(self.num_threads, 4))
            if warm_vad:
                self.lib.SherpaMnnDestroyVoiceActivityDetector(warm_vad)

        t0 = time.perf_counter()
        self._rec = self.lib.SherpaMnnCreateOnlineRecognizer(byref(cfg))
        self.cold_load_ms = round((time.perf_counter() - t0) * 1000.0, 2)
        if not self._rec:
            raise RuntimeError(f"Failed to create SherpaMnnOnlineRecognizer from {self.model_dir}")

        with _TELEMETRY_LOCK:
            _EVER_LOADED_ENGINE = True
            _ACTIVE_ENGINES += 1

    def close(self) -> None:
        global _ACTIVE_ENGINES
        with self._lock:
            if getattr(self, "_rec", None):
                self.lib.SherpaMnnDestroyOnlineRecognizer(self._rec)
                self._rec = None
                with _TELEMETRY_LOCK:
                    _ACTIVE_ENGINES = max(0, _ACTIVE_ENGINES - 1)

    def __del__(self) -> None:
        try:
            self.close()
        except Exception:
            pass

    def _create_vad(self, num_threads: int = 1) -> Optional[c_void_p]:
        if not self.vad_model_path or not self.vad_model_path.is_file():
            return None
        vad_b = str(self.vad_model_path).encode("utf-8")
        prov_b = b"cpu"
        vcfg = SherpaMnnVadModelConfig()
        vcfg.silero_vad.model = vad_b
        vcfg.silero_vad.threshold = 0.50
        vcfg.silero_vad.min_silence_duration = 0.25
        vcfg.silero_vad.min_speech_duration = 0.15
        vcfg.silero_vad.window_size = 512
        vcfg.silero_vad.max_speech_duration = 20.0
        vcfg.sample_rate = 16000
        vcfg.num_threads = max(1, int(num_threads))
        vcfg.provider = prov_b
        vcfg.debug = 0
        return self.lib.SherpaMnnCreateVoiceActivityDetector(byref(vcfg), c_float(60.0))

    def segment_with_silero_vad(self, samples_16k: np.ndarray) -> List[Tuple[int, np.ndarray]]:
        """Segments float32 [-1, 1] 16 kHz audio via MIT Silero VAD."""
        vad = self._create_vad()
        if not vad:
            return [(0, samples_16k)]
        lead_samples = 4800  # 0.3s silence warmup
        padded = np.concatenate(
            [
                np.zeros(lead_samples, dtype=np.float32),
                np.ascontiguousarray(samples_16k, dtype=np.float32),
            ]
        )
        segments: List[Tuple[int, np.ndarray]] = []

        def collect_vad() -> None:
            while not self.lib.SherpaMnnVoiceActivityDetectorEmpty(vad):
                seg_p = self.lib.SherpaMnnVoiceActivityDetectorFront(vad)
                if seg_p and seg_p.contents.n > 0:
                    cnt = int(seg_p.contents.n)
                    start = max(0, int(seg_p.contents.start) - lead_samples)
                    seg_np = np.ctypeslib.as_array(seg_p.contents.samples, shape=(cnt,)).copy()
                    segments.append((start, seg_np))
                if seg_p:
                    self.lib.SherpaMnnDestroySpeechSegment(seg_p)
                self.lib.SherpaMnnVoiceActivityDetectorPop(vad)

        try:
            win = 512
            pos = 0
            n_total = len(padded)
            while pos < n_total:
                chunk = padded[pos : min(pos + win, n_total)]
                ptr = chunk.ctypes.data_as(POINTER(c_float))
                self.lib.SherpaMnnVoiceActivityDetectorAcceptWaveform(vad, ptr, len(chunk))
                pos += len(chunk)
                collect_vad()

            self.lib.SherpaMnnVoiceActivityDetectorFlush(vad)
            collect_vad()
        finally:
            self.lib.SherpaMnnDestroyVoiceActivityDetector(vad)

        return segments

    def _read_stream_text(self, stream: c_void_p) -> str:
        res_p = self.lib.SherpaMnnGetOnlineStreamResult(self._rec, stream)
        if not res_p:
            return ""
        try:
            raw = res_p.contents.text
            return raw.decode("utf-8", errors="replace").strip() if raw else ""
        finally:
            self.lib.SherpaMnnDestroyOnlineRecognizerResult(res_p)

    def transcribe(
        self,
        samples_16k: np.ndarray,
        mode: str = "streaming",
        use_vad: bool = True,
        chunk_ms: int = 60,
    ) -> Dict[str, Any]:
        """Runs 60 ms streaming or whole-segment offline transcription with full telemetry."""
        arr = np.ascontiguousarray(samples_16k, dtype=np.float32)
        audio_sec = max(1e-6, len(arr) / 16000.0)
        audio_ms = audio_sec * 1000.0

        with self._lock:
            if mode.lower().startswith("stream"):
                out = self._run_streaming_locked(arr, audio_ms, use_vad=use_vad, chunk_ms=chunk_ms)
            else:
                out = self._run_offline_locked(arr, audio_ms, use_vad=use_vad)

        out["cold_load_ms"] = self.cold_load_ms
        out["threads"] = self.num_threads
        return out

    def _run_streaming_locked(
        self, arr: np.ndarray, audio_ms: float, use_vad: bool, chunk_ms: int
    ) -> Dict[str, Any]:
        tracker = _InferenceTelemetryTracker()
        t0 = time.perf_counter()
        step = max(320, int(16000 * chunk_ms / 1000))
        vad = self._create_vad() if use_vad else None
        vad_segments = 0
        vad_speech_seen = False

        first_token_ms: Optional[float] = None
        tail = np.zeros(24000, dtype=np.float32)  # 1.5s tail silence flush for right-context lookahead
        tail_ptr = tail.ctypes.data_as(POINTER(c_float))

        stream = self.lib.SherpaMnnCreateOnlineStream(self._rec)
        try:
            pos = 0
            n_total = len(arr)
            while pos < n_total:
                chunk = np.ascontiguousarray(arr[pos : min(pos + step, n_total)], dtype=np.float32)
                pos += len(chunk)
                ptr = chunk.ctypes.data_as(POINTER(c_float))

                if vad:
                    self.lib.SherpaMnnVoiceActivityDetectorAcceptWaveform(vad, ptr, len(chunk))
                    if self.lib.SherpaMnnVoiceActivityDetectorDetected(vad):
                        vad_speech_seen = True
                    while not self.lib.SherpaMnnVoiceActivityDetectorEmpty(vad):
                        vad_segments += 1
                        self.lib.SherpaMnnVoiceActivityDetectorPop(vad)

                self.lib.SherpaMnnOnlineStreamAcceptWaveform(stream, 16000, ptr, len(chunk))
                while self.lib.SherpaMnnIsOnlineStreamReady(self._rec, stream):
                    self.lib.SherpaMnnDecodeOnlineStream(self._rec, stream)

                tracker.sample_if_due()
                if first_token_ms is None:
                    partial = self._read_stream_text(stream)
                    if partial:
                        first_token_ms = (time.perf_counter() - t0) * 1000.0

            if vad:
                self.lib.SherpaMnnVoiceActivityDetectorFlush(vad)
                while not self.lib.SherpaMnnVoiceActivityDetectorEmpty(vad):
                    vad_segments += 1
                    self.lib.SherpaMnnVoiceActivityDetectorPop(vad)
                if vad_segments == 0 and vad_speech_seen:
                    vad_segments = 1

            self.lib.SherpaMnnOnlineStreamAcceptWaveform(stream, 16000, tail_ptr, len(tail))
            self.lib.SherpaMnnOnlineStreamInputFinished(stream)
            while self.lib.SherpaMnnIsOnlineStreamReady(self._rec, stream):
                self.lib.SherpaMnnDecodeOnlineStream(self._rec, stream)
                tracker.sample_if_due()
            text = self._read_stream_text(stream)
            if text and first_token_ms is None:
                first_token_ms = (time.perf_counter() - t0) * 1000.0
        finally:
            self.lib.SherpaMnnDestroyOnlineStream(stream)
            if vad:
                self.lib.SherpaMnnDestroyVoiceActivityDetector(vad)

        compute_ms = (time.perf_counter() - t0) * 1000.0
        perf = tracker.finalize()
        res = {
            "text": text,
            "mode": "streaming",
            "audio_sec": round(audio_ms / 1000.0, 2),
            "audio_ms": round(audio_ms, 2),
            "latency_ms": round(compute_ms, 2),
            "first_token_ms": round(first_token_ms if first_token_ms is not None else compute_ms, 2),
            "rtf": round(compute_ms / audio_ms, 4),
            "vad_segments": max(1, vad_segments) if (use_vad and text) else vad_segments,
        }
        res.update(perf)
        return res

    def _run_offline_locked(
        self, arr: np.ndarray, audio_ms: float, use_vad: bool
    ) -> Dict[str, Any]:
        tracker = _InferenceTelemetryTracker()
        t0 = time.perf_counter()
        raw_segs = self.segment_with_silero_vad(arr) if use_vad else [(0, arr)]
        tracker.sample_if_due()
        vad_count = len(raw_segs)
        if not raw_segs:
            raw_segs = [(0, arr)]

        texts: List[str] = []
        seg_details: List[Dict[str, Any]] = []
        tail = np.zeros(24000, dtype=np.float32)
        tail_ptr = tail.ctypes.data_as(POINTER(c_float))

        for start_samp, seg_pcm in raw_segs:
            seg_c = np.ascontiguousarray(seg_pcm, dtype=np.float32)
            stream = self.lib.SherpaMnnCreateOnlineStream(self._rec)
            try:
                self.lib.SherpaMnnOnlineStreamAcceptWaveform(
                    stream, 16000, seg_c.ctypes.data_as(POINTER(c_float)), len(seg_c)
                )
                self.lib.SherpaMnnOnlineStreamAcceptWaveform(stream, 16000, tail_ptr, len(tail))
                self.lib.SherpaMnnOnlineStreamInputFinished(stream)
                while self.lib.SherpaMnnIsOnlineStreamReady(self._rec, stream):
                    self.lib.SherpaMnnDecodeOnlineStream(self._rec, stream)
                    tracker.sample_if_due()
                t_seg = self._read_stream_text(stream)
                if t_seg:
                    texts.append(t_seg)
                seg_details.append(
                    {
                        "start_s": round(start_samp / 16000.0, 2),
                        "end_s": round((start_samp + len(seg_c)) / 16000.0, 2),
                        "text": t_seg,
                    }
                )
            finally:
                self.lib.SherpaMnnDestroyOnlineStream(stream)

        compute_ms = (time.perf_counter() - t0) * 1000.0
        perf = tracker.finalize()
        res = {
            "text": " ".join(texts).strip(),
            "mode": "offline",
            "audio_sec": round(audio_ms / 1000.0, 2),
            "audio_ms": round(audio_ms, 2),
            "latency_ms": round(compute_ms, 2),
            "first_token_ms": round(compute_ms, 2),
            "rtf": round(compute_ms / audio_ms, 4),
            "vad_segments": vad_count,
            "segments": seg_details,
        }
        res.update(perf)
        return res
