<div align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/voxnexus-logo-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="assets/voxnexus-logo-light.svg">
    <img alt="VoxNexus" src="assets/voxnexus-logo-light.svg" width="176">
  </picture>
  <p align="center">
    <a href="https://github.com/VoxNexusAI"><img src="https://img.shields.io/badge/GitHub-Code-eaeaea?logo=github&logoColor=white" alt="GitHub" height="20"></a>
    <a href="https://huggingface.co/voxnexusai"><img src="https://img.shields.io/badge/Hugging%20Face-Models-FFD21E?logo=huggingface&logoColor=white" alt="Hugging Face" height="20"></a>
    <br>
    <a href="https://discord.gg/cA7wdr5uM"><img src="https://img.shields.io/badge/Discord-Join-eaeaea?logo=discord&logoColor=white" alt="Discord" height="20"></a>
    <a href="https://x.com/VoxNexusAI"><img src="https://img.shields.io/badge/X-%40VoxNexusAI-eaeaea?logo=x&logoColor=white" alt="X" height="20"></a>
    <a href="https://www.linkedin.com/company/voxnexus-ai/posts/"><img src="https://img.shields.io/badge/LinkedIn-Updates-0A66C2?logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCIgZmlsbD0id2hpdGUiPjxwYXRoIGQ9Ik0xOSAzYTIgMiAwIDAgMSAyIDJ2MTRhMiAyIDAgMCAxLTIgMkg1YTIgMiAwIDAgMS0yLTJWNWEyIDIgMCAwIDEgMi0yaDE0bS0uNSAxNS41di01LjNhMy4yNiAzLjI2IDAgMCAwLTMuMjYtMy4yNmMtLjg1IDAtMS44NC41Mi0yLjI4IDEuM3YtMS4xMWgtMi43OXY4LjM3aDIuNzl2LTQuOTNjMC0uNzcuNjItMS40IDEuMzktMS40YTEuNCAxLjQgMCAwIDEgMS40IDEuNHY0LjkzaDIuNzVNNi44OCA4LjU2YTEuNjggMS42OCAwIDAgMCAxLjY4LTEuNjhjMC0uOTMtLjc1LTEuNjktMS42OC0xLjY5YTEuNjkgMS42OSAwIDAgMC0xLjY5IDEuNjljMCAuOTMuNzYgMS42OCAxLjY5IDEuNjhtMS4zOSA5Ljk0di04LjM3SDUuNXY4LjM3aDIuNzd6Ii8%2BPC9zdmc%2B" alt="LinkedIn" height="20"></a>
  </p>
  <p align="center">
    <a href="https://www.voxnexus.ai">Website</a> ·
    <a href="https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo">Live&nbsp;Demo</a> ·
    <a href="https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn">C/C++&nbsp;Engine</a> ·
    <a href="https://github.com/VoxNexusAI/VoxNexus-ASR-Demo">Client&nbsp;Demos</a> ·
    <a href="https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1">Chinese&nbsp;Model</a> ·
    <a href="https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1">English&nbsp;Model</a> ·
    <a href="https://voxnexus.ai/community-license/register">Commercial&nbsp;License</a>
  </p>
</div>

# VoxNexus ASR for Android (`android/`)

**Official 100% on-device Android reference application (`ai.voxnexus.asr.demo`) for streaming and offline speech recognition across 64-bit flagships and 32-bit Android Go phones, powered by [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) and MIT-licensed [`Silero VAD`](https://github.com/snakers4/silero-vad).**

[![License](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](LICENSE)
[![Android](https://img.shields.io/badge/Android-7.0%2B_(API_24--35)_%7C_16KB_Page_Aligned-brightgreen)](#53-building-from-source)
[![ABIs](https://img.shields.io/badge/ABI-arm64--v8a_%7C_armeabi--v7a-informational)](#21-end-to-end-apk-real-device-verification-matrix)
[![Live Demo](https://img.shields.io/badge/%F0%9F%8E%99%EF%B8%8F_HF_Space-voxnexus--asr--demo-yellow)](https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo)

- **C/C++ Inference Runtime**: <https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn>
- **Live Interactive Web Space**: <https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo>
- **Chinese Single-File `.zip` (`29.51 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1>
- **English Single-File `.zip` (`24.50 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1>
- **Commercial License Registration**: <https://voxnexus.ai/community-license/register>

> **Free for Evaluation**: Evaluation, academic research, and non-commercial use require no fee or approval. Before deploying in a commercial product, complete instant registration at [`voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register) or via the Hugging Face gated model access form.

---

## 1. Overview & Key Features

**`VoxNexus-ASR-Android`** (`ai.voxnexus.asr.demo`) demonstrates how to ship real-time streaming and offline speech recognition in a compact **`6.78 MB`** universal Android APK using the `VoxNexus-sherpa-mnn` C API with zero external UI framework bloat.

### Key Highlights

1. **Zero Bundled ASR Model Weights + 4 Frictionless Import Channels**  
   Neither the Git repository nor the release APK bundles `VoxNexus-ASR-zh` or `VoxNexus-ASR-en` weights. Users can load models via **1-file mobile browser `.zip` import (no token required)**, **in-app `HF_TOKEN` auto-extract download**, **Android SAF folder / multi-select loose files import** (automatically normalizing browser duplicate filenames like `encoder (1).mnn`), or **`adb push` directory scan**, preserving companion `LICENSE` and `NOTICE` files automatically.
2. **Universal 64-Bit & 32-Bit Edge Coverage (Android 15+ 16 KB Page-Aligned)**  
   Packages both `arm64-v8a` and `armeabi-v7a` native libraries built with `-Wl,-z,max-page-size=16384` for Android 15/16 16 KB page compatibility while running smoothly on 28nm 2 GB RAM 32-bit Android 12 Go entry-level devices.
3. **Dual Transcription Modes + Configurable `1T / 2T / 4T` Engine Threads (Locked During Active Runs)**
   - **Live Streaming Mic**: Low-latency `16 kHz` `AudioRecord` capture + real-time `Silero VAD` voice activity endpointing + `60 ms` streaming transducer decoding (plus 1-tap streaming of built-in `4.0 s` samples or custom `.wav` files).
   - **Offline Audio File**: Reuses the **exact same `.mnn` model directory** to transcribe built-in `4.0 s` Chinese/English samples in one tap or any `.wav` file picked via Android SAF (`Silero VAD` speech segmentation + whole-segment decoding).
   - **Active-Run Configuration Lock**: Locks thread (`1T / 2T / 4T`), language (`ZH / EN`), and mode (`Streaming / Offline`) controls during active microphone capture or file decoding, and resets single-run telemetry cleanly whenever configuration changes while idle.
4. **Isolated ASR (`Avg` & `Peak`) vs. System Load 4-Card Telemetry HUD**  
   Separates pure **ASR Engine + Model** footprint (`ASR Avg · Peak MB` excluding the Android UI shell baseline) and **1-ns JNI `CLOCK_PROCESS_CPUTIME_ID` ASR CPU Load** (`0–100%` normalized across logical SoC cores, `Avg` & `5 ms`-window `Peak`) above each card's divider from foreground-only **System RAM** (`ActivityManager.MemoryInfo`) and **System CPU** (`/proc/stat` or `cpufreq` clock utilization) below the divider.
5. **100% Offline On-Device Privacy**  
   Once weights are imported locally, the app operates completely offline in Airplane Mode — zero audio waveforms or transcripts ever leave the device (see [`PRIVACY.md`](PRIVACY.md)).

---

## 1.5 Visual App Overview & Illustrated User Guide

### Step 1 — Unlocking Gated Models on Hugging Face & Commercial Registration

`VoxNexus-ASR-Android` (`6.76 MB` universal APK) ships **zero bundled ASR weights**. On first launch, the app presents a transparent usage notice alongside a 4-way Hugging Face and local model loader:

1. **Free Evaluation vs. Commercial Registration**: Evaluation, academic research, and non-commercial testing require no fee or approval under the **VoxNexus ASR Community License 1.0**. Before deploying in a commercial application or product, complete instant registration at [`https://voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register) (or check commercial use on the Hugging Face gated form).
2. **Unlock Official Gated Models Once**: Sign in to Hugging Face and submit the gated access form on [`voxnexusai/VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) (`29.51 MiB`) and/or [`voxnexusai/VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) (`24.50 MiB`).
3. **Import Weights via Any of 4 Built-in Channels**:
   - **Channel 1 — Mobile Browser `.zip` Import *(Recommended — No Token Needed)***: Tap **`1. Open Hugging Face`** to download `VoxNexus-ASR-zh-mnn.zip` or `VoxNexus-ASR-en-mnn.zip` directly in your phone browser, then tap **`Import ZIP / Folder / Files`** -> **`1. Select .zip Archive`**.
   - **Channel 2 — In-App `HF_TOKEN` Auto-Extract Download**: Tap **`2. In-App Download with HF Token`**, paste a Read-scoped `hf_...` token, and let the app download, verify, and extract the archive over HTTPS.
   - **Channel 3 — Android SAF Folder or Loose Files Picker**: Pick an unzipped folder (`2. Select Model Folder`) or multi-select `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, and `tokens.txt` (`3. Select Loose Files` — duplicate browser suffixes such as `encoder (1).mnn` are normalized automatically).
   - **Channel 4 — Developer `adb push` Directory Scan**: Push weights into `/sdcard/Android/data/ai.voxnexus.asr.demo/files/models/{zh,en}/` and tap **`Load Model`**.

<div align="center">
  <img src="../docs/screenshots/android_model_import.png" alt="VoxNexus ASR Android — Commercial Registration Notice & 4-Way Model Import UI" width="340">
  <p><em>First-launch Commercial Registration &amp; Evaluation Notice overlaid on the 4-way Hugging Face / local Model Manager card (captured on physical TECNO CN7c).</em></p>
</div>

### Step 2 — Running Live Streaming (`60 ms`) & Offline Speech Recognition

Once the status pill switches to **`Ready`**, select **`1T` / `2T` / `4T`** CPU threads, toggle between **`Chinese (ZH-28M)`** and **`English (EN-24M)`**, and tap **`Start Live Mic`**, **`Sample (4.0s)`** / **`Stream WAV...`** (`60 ms` chunks + `Silero VAD`), or switch to **`Offline File`** (`Transcribe Sample (4.0s)` / `Select WAV...`). The 4-card hardware telemetry HUD reports:

- **`RTF`**: `compute_ms / audio_ms` with speed multiplier badge (`15.3x RT`) above the divider and `Cold Load` latency below.
- **`FIRST TOKEN` / `DECODE LATENCY`**: Streaming `60 ms` TTFT (`Total Compute` detail) or Offline `VAD + Segment Decode` latency above the divider and `Silero VAD` segment count below.
- **`ASR MEMORY`**: Pure ASR Engine + Model footprint (`ASR Avg · Peak MB`, `0.0 MB` when unloaded) above the divider, separated from `Sys x.x/x GB (xx%) · UI xxM` below.
- **`ASR CPU LOAD`**: Isolated ASR CPU utilization (`0–100%` across logical cores via 1-ns JNI `CLOCK_PROCESS_CPUTIME_ID`, `ASR Avg · Peak %`) above the divider, separated from System CPU (`/proc/stat`, `cpufreq`, or `OS Isolated`) below.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="../docs/screenshots/android_zh_stream.png" alt="VoxNexus ASR Android — Real-Device Chinese 60 ms Streaming Recognition" width="320">
      <br>
      <strong>Chinese <code>60 ms</code> Streaming + 4-Metric HUD (Physical <code>TECNO CN7c</code>)</strong>
    </td>
    <td width="50%" align="center">
      <img src="../docs/screenshots/android_en_stream.png" alt="VoxNexus ASR Android — Real-Device English 60 ms Streaming Recognition" width="320">
      <br>
      <strong>English <code>60 ms</code> Streaming + 4-Metric HUD (Physical <code>TECNO CN7c</code>)</strong>
    </td>
  </tr>
</table>

---

## 2. Measured Performance & Accuracy

### 2.1 End-to-End APK Real-Device Verification Matrix

Measured directly with the signed `VoxNexus-ASR-Android-v0.1.0.apk` (`6.76 MB`) via automated on-device verification (`Silero VAD` active, `4.00 s` `16 kHz` Chinese and English speech samples):

| Hardware Tier & Device | SoC & Android ABI | Chinese Stream `RTF`<br>(`VoxNexus-ASR-zh`) | English Stream `RTF`<br>(`VoxNexus-ASR-en`) | Cold Model Load | Process `PSS` Memory |
| --- | --- | :---: | :---: | :---: | :---: |
| **Android Flagship**<br>**Samsung Galaxy S25 Ultra** | `Snapdragon 8 Elite` (3nm)<br>Android 15 · `arm64-v8a` (`2T`) | **`0.0187`** | **`0.0170`** | **`57 ms`** | `119 - 124 MB` |
| **Android Mid-Range**<br>**TECNO CN7c / CAMON 40 Pro** | `Dimensity 7300` (4nm)<br>Android 16 · `arm64-v8a` (`4T`) | **`0.0619`** | **`0.0501`** | **`115 - 133 ms`** | `182 - 188 MB` |
| **32-Bit Entry-Level**<br>**TECNO POP 7 (2 GB RAM)** | `UNISOC SC9863A` (28nm Cortex-A55)<br>Android 12 Go · `armeabi-v7a` (`4T`) | **`0.5508`** | **`0.5063`** | **`746 - 790 ms`** | `90 - 97 MB` |

### 2.2 6-Tier Mobile Engine Latency Benchmark (`AISHELL-100`) vs. Open-Source Baselines

Evaluated in isolated cold foreground processes on 100 utterances from the public `AISHELL-1` test split (`496.38 s`, `modified_beam_search`, `beam=4, blank_penalty=0.6`), comparing `VoxNexus-sherpa-mnn` (`VoxNexus-ASR-zh-28M-v1` W8) against upstream `alibaba/MNN 3.6.2` and `sherpa-onnx v2.0.2` (`ONNX Runtime 1.28.2`):

| Mobile Device & SoC | Threads | `VoxNexus` Stream `RTF`<br>(vs. Upstream MNN) | Active Chunk `P50 / P95` | `VoxNexus` Offline `RTF`<br>(Utt `P50`) | Cold Load<br>(vs. `sherpa-onnx` 23M) | Peak Process `PSS` |
| --- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Galaxy S25 Ultra** (Snapdragon 8 Elite) | `2T` | **`0.0138`** (`-36.8%`) | `12.1 / 15.7 ms` | **`0.0141`** (`65.9 ms`) | **`56.7 ms`** (vs `445.8 ms`) | `149.4 MiB` |
| **Google Pixel 8** (Tensor G3) | `4T` | **`0.0251`** (`-58.3%`) | `22.3 / 28.9 ms` | **`0.0324`** (`165.7 ms`) | **`108.6 ms`** (vs `932.0 ms`) | `145.7 MiB` |
| **TECNO CN7c** (Dimensity 7300) | `4T` | **`0.0399`** (`-43.8%`) | `34.3 / 52.1 ms` | **`0.0382`** (`182.9 ms`) | **`128.3 ms`** (vs `1.45 s`) | `184.9 MiB` |
| **Motorola Moto G05** (Helio G81) | `2T` | **`0.1311`** (`-37.8%`) | `116.3 / 155.0 ms` | **`0.1375`** (`590 ms`) | **`312.4 ms`** (vs `4.12 s`) | `134.7 MiB` |
| **TECNO POP 7** (32-bit Android Go) | `4T` | **`0.3888`** (`-37.6%`) | `341.1 / 440.2 ms` | **`0.3856`** (`1.82 s`) | **`720.6 ms`** (vs `11.25 s`) | `85.8 MiB` |
| *Cross-OS Ref: iPhone 16 Pro (A18 Pro)* | `2T` | `0.0126` (`-27.1%`) | `11.1 / 13.2 ms` | `0.0131` (`59.3 ms`) | `49.9 ms` (vs `271.2 ms`) | `82.3 MiB` (`phys`) |

- **Official [`Open VN`](https://github.com/VoxNexusAI/voxnexus-asr-bench) Benchmark Accuracy**: [`VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) achieves **`11.35%` offline / `12.76%` streaming (`0.96 s`) CER** across 20 Mandarin components (`380.0 h`), and [`VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) achieves **`11.81%` offline / `13.09%` streaming (`0.96 s`) WER** across 27 English components (`865.6 h`, **`7.98%` / `8.94%` WER** on the 7 Open ASR Leaderboard sets), outputting native capitalization and punctuation.

---

## 3. Ecosystem & Cross-Repo Dependencies

`android/` links the `VoxNexus-sherpa-mnn` Android prebuilt SDKs via JNI and loads single-file `.zip` or loose `.mnn` model packages distributed on Hugging Face:

```mermaid
flowchart TD
    REG["Commercial License Portal (voxnexus.ai/community-license/register)"]
    HF_ZH["HF Model: voxnexusai/VoxNexus-ASR-zh-28M-v1 (VoxNexus-ASR-zh-mnn.zip 29.51 MiB)"]
    HF_EN["HF Model: voxnexusai/VoxNexus-ASR-en-24M-v1 (VoxNexus-ASR-en-mnn.zip 24.50 MiB)"]
    ENG["C/C++ Runtime: VoxNexusAI/VoxNexus-sherpa-mnn v0.1.0 (16 KB Aligned arm64 & armv7 SDKs)"]
    AND["Android Client: VoxNexusAI/VoxNexus-ASR-Demo/android v0.1.0 (Universal APK 6.76 MiB + Silero VAD)"]
    SPC["Web Space: voxnexusai/voxnexus-asr-demo (Side-by-Side Arena)"]

    REG -. "Gated Access & Commercial Registration" .-> HF_ZH
    REG -. "Gated Access & Commercial Registration" .-> HF_EN
    ENG == "scripts/fetch-prebuilt-sdk.sh -> third_party/VoxNexus-sherpa-mnn" ==> AND
    HF_ZH == "Browser .zip / HF_TOKEN / SAF / adb push" ==> AND
    HF_EN == "Browser .zip / HF_TOKEN / SAF / adb push" ==> AND
    ENG == "linux-x64 .so Runtime" ==> SPC
    HF_ZH == "Read-Only Volume /models/vox-asr-zh" ==> SPC
    HF_EN == "Read-Only Volume /models/vox-asr-en" ==> SPC
```

### Component & Version Dependency Matrix

| Component | Upstream Repository / Asset | Version | Size & SHA-256 Digest | Integration Path in Android Project | License |
| --- | --- | :---: | --- | --- | --- |
| **1. Android Client (This Directory)** | [`VoxNexusAI/VoxNexus-ASR-Demo`](https://github.com/VoxNexusAI/VoxNexus-ASR-Demo) (`android/`) | `v0.1.0` | `VoxNexus-ASR-Android-v0.1.0.apk` (`6.78 MiB`)<br>`SHA-256: 999d9637a3badb5b...` | `app/` (`compileSdk 35`, `minSdk 24`, Java 11 + C++17 JNI) | Apache-2.0 |
| **2. Android `arm64-v8a` SDK** | [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) | `v0.1.0` | `VoxNexus-sherpa-mnn-v0.1.0-android-arm64-v8a.tar.gz` (`7.72 MB`) | Staged at `third_party/VoxNexus-sherpa-mnn/arm64-v8a/` via `./scripts/fetch-prebuilt-sdk.sh` | Apache-2.0 |
| **3. Android `armeabi-v7a` SDK** | [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) | `v0.1.0` | `VoxNexus-sherpa-mnn-v0.1.0-android-armeabi-v7a.tar.gz` (`7.01 MB`) | Staged at `third_party/VoxNexus-sherpa-mnn/armeabi-v7a/` via `./scripts/fetch-prebuilt-sdk.sh` | Apache-2.0 |
| **4. Bundled Voice Activity Detector** | `Silero VAD` | MIT | `silero_vad.mnn` (bundled in APK) | `app/src/main/assets/vad/silero_vad.mnn` (unpacked automatically on first launch) | MIT |
| **5. Chinese `.zip` Model Bundle** | [`voxnexusai/VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) | `v1` | `VoxNexus-ASR-zh-mnn.zip` (`29.51 MiB`)<br>`SHA-256: 1fb560b15c0a6ed0...` | Imported at runtime into `/sdcard/Android/data/ai.voxnexus.asr.demo/files/models/zh/` | VoxNexus ASR Community 1.0 |
| **6. English `.zip` Model Bundle** | [`voxnexusai/VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) | `v1` | `VoxNexus-ASR-en-mnn.zip` (`24.50 MiB`)<br>`SHA-256: 5669503f4cb00074...` | Imported at runtime into `/sdcard/Android/data/ai.voxnexus.asr.demo/files/models/en/` | VoxNexus ASR Community 1.0 |
| **7. Companion Web Arena Space** | [`voxnexusai/voxnexus-asr-demo`](https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo) | — | Hosted browser evaluation & baseline arena | Zero-install browser evaluation & multi-model comparison | — |

---

## 4. 5-Minute Step-by-Step Quick Start

### Track A: Mobile-Only Quick Start *(No PC or Token Needed)*

1. **Install APK**: Download and install signed **`VoxNexus-ASR-Android-v0.1.0.apk`** (`6.76 MB`) from GitHub Releases and acknowledge the first-launch notice.
2. **Download 1-File `.zip` in Mobile Browser**: Tap **`1. Open Hugging Face`** inside the app to visit [`VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) (or switch to English for [`VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1)), submit the gated registration form once, and download **`VoxNexus-ASR-zh-mnn.zip`** (`29.51 MiB`) or **`VoxNexus-ASR-en-mnn.zip`** (`24.50 MiB`) directly in your phone browser.
3. **Import & Speak**: Return to the app, tap **`Import ZIP / Folder / Files`** -> **`1. Select .zip Archive`**, pick the downloaded `.zip` archive, and start speaking with **`Start Live Mic`** or tap a built-in `4.0 s` sample button.

### Track B: Developer `adb` 3-Command Quick Start

With USB debugging enabled and a downloaded model directory on your workstation, run these three single-line commands:

```bash
# 1. Install the universal APK and create the external app model directory
adb install -r VoxNexus-ASR-Android-v0.1.0.apk && adb shell mkdir -p /sdcard/Android/data/ai.voxnexus.asr.demo/files/models/zh

# 2. Push the Chinese .mnn model directory directly to the phone
adb push ./VoxNexus-ASR-zh/. /sdcard/Android/data/ai.voxnexus.asr.demo/files/models/zh/

# 3. Trigger automated streaming + offline + Silero VAD verification and print the JSON report
adb shell am start -W -n ai.voxnexus.asr.demo/.MainActivity --es auto_test_lang zh && sleep 5 && adb shell cat /sdcard/Android/data/ai.voxnexus.asr.demo/files/auto_test/result_zh.json
```

---

## 5. Detailed Model Import, Build, Verification & JNI Guide

### 5.1 Directory Structure

```text
android/
├── app/
│   ├── build.gradle                       # Android build config (minSdk 24, targetSdk 35, NDK 27.2.12479018)
│   └── src/main/
│       ├── AndroidManifest.xml            # Requests RECORD_AUDIO & INTERNET only (zero storage permissions)
│       ├── assets/
│       │   ├── vad/silero_vad.mnn         # Bundled MIT-licensed Silero VAD MNN graph
│       │   ├── samples/sample_{zh,en}_16k.wav # Built-in 4.0s 16kHz Chinese & English verification clips
│       │   └── licenses/                  # Default companion model LICENSE / NOTICE templates
│       ├── cpp/
│       │   ├── CMakeLists.txt             # JNI CMake build (shared .so or static .a linking, 16KB aligned)
│       │   ├── include/sherpa-mnn/c-api/c-api.h # Standard sherpa-mnn C API header
│       │   └── voxnexus_asr_jni.cpp       # C++17 JNI bridge for streaming/offline ASR + Silero VAD
│       └── java/ai/voxnexus/asr/demo/
│           ├── MainActivity.java          # Dark-theme UI, dual-mode controls, 4-metric HUD & auto_test_lang
│           ├── ModelRepository.java       # 4-channel downloader, ZIP/SAF importer & filename normalizer
│           ├── VoxNexusAsrBridge.java     # Native JNI method declarations
│           ├── TelemetrySampler.java      # Debug.getPss() memory & /proc/self/stat CPU sampler
│           └── LicenseActivity.java       # In-app open-source license & privacy viewer
├── scripts/
│   └── fetch-prebuilt-sdk.sh              # Fetches & stages arm64-v8a & armeabi-v7a prebuilt SDK tarballs
├── PRIVACY.md                             # 100% on-device zero-upload privacy statement
├── NOTICE                                 # Open-source attributions
└── CHANGELOG.md                           # Release changelog
```

### 5.2 All 4 Model Acquisition & Local Import Flows

A complete per-language model directory contains 6 files: `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, `tokens.txt`, `LICENSE`, and `NOTICE` (if only the 4 core inference files are imported, `ModelRepository` automatically provisions the companion `LICENSE` and `NOTICE` files).

1. **Channel 1 — Mobile Browser 1-File `.zip` Download + Import *(Recommended — No Token Needed)***  
   Download `VoxNexus-ASR-zh-mnn.zip` or `VoxNexus-ASR-en-mnn.zip` in your mobile browser, then tap **`Import ZIP / Folder / Files`** -> **`1. Select .zip Archive`**. Nested directory structures and multi-language archives are scored and matched automatically.
2. **Channel 2 — In-App Direct Download with `HF_TOKEN`**  
   Tap **`2. In-App Download with HF Token`**, paste a personal read-only token (`hf_...`), and the app downloads and extracts `VoxNexus-ASR-{zh,en}-mnn.zip` atomically over HTTPS (with automatic per-file fallback).
3. **Channel 3 — Android SAF Folder or Loose Files Import (`Downloads/`)**  
   Already have unzipped `.mnn` files on the phone? Tap **`Import ZIP / Folder / Files`**:
   - **`2. Select Model Folder`**: Pick any model folder via Android Storage Access Framework (zero storage permissions needed).
   - **`3. Select Loose Files`**: Long-press in Android's `Downloads/` picker to multi-select `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, and `tokens.txt` (or import incrementally); browser duplicate suffixes such as `encoder (1).mnn` or `tokens-1.txt` are normalized automatically.
4. **Channel 4 — `adb push` for Offline Lab / Benchmark Devices**  
   Push model directories directly over USB and tap **`4. Scan App Model Dir & Load`**:
   ```bash
   adb push ./VoxNexus-ASR-zh/. /sdcard/Android/data/ai.voxnexus.asr.demo/files/models/zh/
   adb push ./VoxNexus-ASR-en/. /sdcard/Android/data/ai.voxnexus.asr.demo/files/models/en/
   ```

### 5.3 Building from Source

#### Prerequisites
- **JDK**: `17` or newer (Java source/target compatibility is Java 11)
- **Android SDK**: `compileSdk 35`, `build-tools 35.0.0`, `CMake 3.22.1`
- **Android NDK**: `27.2.12479018` (`r27c` or compatible)

#### Standard Build Commands

```bash
# 1. Download and stage official VoxNexus-sherpa-mnn Android prebuilt SDKs (arm64-v8a & armeabi-v7a)
./scripts/fetch-prebuilt-sdk.sh

# 2. Build installable Debug APK (or ./gradlew assembleRelease for unsigned release APK)
./gradlew assembleDebug
```

#### Linking Custom-Built `VoxNexus-sherpa-mnn` Native Libraries

If you build custom Android SDKs from [`VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn), copy the `sdk/` output directories into `third_party/VoxNexus-sherpa-mnn/<abi>/` (`app/src/main/cpp/CMakeLists.txt` supports both shared `libMNN.so` + `libsherpa-mnn-c-api.so` and static `*.a` archives):

```bash
mkdir -p third_party/VoxNexus-sherpa-mnn/arm64-v8a third_party/VoxNexus-sherpa-mnn/armeabi-v7a && cp -R /path/to/VoxNexus-sherpa-mnn/build/android-arm64-v8a/sdk/. third_party/VoxNexus-sherpa-mnn/arm64-v8a/ && cp -R /path/to/VoxNexus-sherpa-mnn/build/android-armeabi-v7a/sdk/. third_party/VoxNexus-sherpa-mnn/armeabi-v7a/
```

### 5.4 Automated Headless Real-Device Verification (`auto_test_lang`)

For device farms and CI regression pipelines, pass `--es auto_test_lang <zh|en>` to run an end-to-end cold-load + `60 ms` streaming + offline WAV + `Silero VAD` verification pass without touch interaction:

```bash
adb shell am start -W -n ai.voxnexus.asr.demo/.MainActivity --es auto_test_lang en
```

Results are emitted to Logcat (`adb logcat -d -s VoxNexusASR:I | grep VOXNEXUS_AUTO_TEST_JSON`) and written atomically to `/sdcard/Android/data/ai.voxnexus.asr.demo/files/auto_test/result_en.json` (`status`, `cold_load_ms`, `streaming.rtf`, `streaming.first_token_ms`, `offline.rtf`, `offline.latency_ms`, `pss_mb`, `cpu_pct`, and `text`).

### 5.5 JNI Bridge Reference (`VoxNexusAsrBridge.java`)

To embed `VoxNexus-sherpa-mnn` in your own Android app, reuse `app/src/main/cpp/voxnexus_asr_jni.cpp` and the 7 static JNI methods in `VoxNexusAsrBridge.java`:

| JNI Method Signature | Purpose |
| --- | --- |
| `long nativeCreateEngine(String modelDir, String vadModelPath, int numThreads)` | Initializes `SherpaMnnOnlineRecognizer` and optional `Silero VAD`, returning a native handle |
| `double nativeGetLastLoadMs(long handle)` | Returns the measured cold model load latency in milliseconds |
| `void nativeStartStream(long handle)` | Resets VAD buffers and creates a fresh online recognition stream |
| `String nativeAcceptStreamChunk(long handle, short[] pcm16, int length, double[] outMetrics)` | Feeds a `16 kHz` `PCM16` audio frame, returning partial text and populating 6 telemetry metrics (`RTF`, TTFT, VAD state, endpoints) |
| `String nativeFinishStream(long handle, double[] outMetrics)` | Appends tail silence, finalizes decoding, and returns final transcript + summary metrics |
| `String nativeTranscribeWaveFileOffline(long handle, String wavPath, double[] outMetrics)` | Runs `Silero VAD` segmentation + whole-segment offline decoding on a `.wav` file |
| `void nativeDestroyEngine(long handle)` | Releases recognizer, stream, and VAD native allocations |

### 5.6 Official Release APK & Signing Certificate Verification

| Verification Property | Official `v0.1.0` Value |
| --- | --- |
| **Release APK Artifact** | `VoxNexus-ASR-Android-v0.1.0.apk` (`6.78 MB` / `7,112,131 bytes`, Universal `arm64-v8a` + `armeabi-v7a`) |
| **APK File `SHA-256`** | `999d9637a3badb5bb49c596372fdde45759a518e9ee9af72f520a1c181a543d9` |
| **Signature Schemes & Subject** | APK Signature Scheme **v2 + v3** (`RSA 4096-bit`) · `CN=VoxNexus Open Source, OU=Speech AI, O=VoxNexus, C=SG` |
| **Certificate `SHA-256` Fingerprint** | `3D:87:1A:51:1A:7B:69:25:B8:41:2C:B6:66:34:7A:ED:2E:E1:9D:7E:E4:C6:90:A7:2F:93:D5:FE:98:3C:3B:A0` |
| **CycloneDX 1.5 SBOM (`SHA-256`)** | `VoxNexus-ASR-Demo-v0.1.0.cdx.json` (`1a1ed6c135ce563041d71f370590ad33871fb2a20a3323ce30464b63bf6baa7e`) |

Verify APK signature integrity with Android SDK `apksigner`:
```bash
apksigner verify --print-certs VoxNexus-ASR-Android-v0.1.0.apk
```

---

## 6. Community, Security & License

- **Bug Reports & Questions**: Please open a **GitHub Issue** in this repository.
- **External Pull Requests**: External PRs are not merged directly at this stage while releases are synchronized from audited upstream snapshots.
- **Security Vulnerabilities**: Report privately to **`developer@voxnexus.ai`**.
- **License Summary**:
  - **Application Source Code & JNI Bridge**: [Apache License 2.0](LICENSE)
  - **Inference Runtime (`VoxNexus-sherpa-mnn`, `alibaba/MNN 3.6.2`, `sherpa-mnn`)**: Apache License 2.0 (see [`NOTICE`](NOTICE) and [`licenses/mnn-sherpa-third-party.txt`](licenses/mnn-sherpa-third-party.txt))
  - **Bundled Voice Activity Detector (`silero_vad.mnn`)**: MIT License ([`app/src/main/assets/vad/LICENSE_SILERO_VAD.txt`](app/src/main/assets/vad/LICENSE_SILERO_VAD.txt))
  - **VoxNexus-ASR Model Weights** *(not included in repository or APK)*: VoxNexus ASR Community License 1.0

---

## 7. Citation

If you use **VoxNexus-ASR**, **VoxNexus-sherpa-mnn**, or the companion demos in your research or product evaluation, please cite:

```bibtex
@software{voxnexus_asr_2026,
  title  = {VoxNexus-ASR: Lightweight On-Device Streaming and Offline Speech Recognition Models and MNN Runtime},
  author = {{VoxNexus Team}},
  year   = {2026},
  url    = {https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn},
  note   = {Models: https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1 and https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1; Live Demo: https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo; Client Demos: https://github.com/VoxNexusAI/VoxNexus-ASR-Demo}
}
```
