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
    <a href="https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1">Chinese&nbsp;Model</a> ·
    <a href="https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1">English&nbsp;Model</a> ·
    <a href="https://voxnexus.ai/community-license/register">Commercial&nbsp;License</a>
  </p>
</div>

# VoxNexus-ASR-Demo

**Official 6-platform on-device & self-hosted speech recognition reference applications (`Android`, `iOS`, `macOS`, `Windows`, `Linux`, and `Self-Hosted Web`) powered by [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) `v0.1.0` (`MNN 3.6.2`) and MIT-licensed [`Silero VAD`](https://github.com/snakers4/silero-vad).**

[![License](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](LICENSE)
[![Mobile_Apple](https://img.shields.io/badge/Mobile_%26_Apple-Android_%7C_iOS_16%2B_%7C_macOS_13%2B-brightgreen)](#1-repository-layout--6-platform-release-matrix)
[![Desktop_Web](https://img.shields.io/badge/Desktop_%26_Web-Windows_x64_%7C_Linux_x64%2Farm64_%7C_Self--Hosted_Web-informational)](#1-repository-layout--6-platform-release-matrix)
[![Live Demo](https://img.shields.io/badge/%F0%9F%8E%99%EF%B8%8F_HF_Space-voxnexus--asr--demo-yellow)](https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo)

- **C/C++ Inference Engine**: <https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn>
- **Live Cloud Browser Arena**: <https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo>
- **Chinese Single-File `.zip` (`29.51 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1>
- **English Single-File `.zip` (`24.50 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1>
- **Commercial License Registration**: <https://voxnexus.ai/community-license/register>

> **Zero Bundled ASR Model Weights**: Neither this repository nor any release package (`.dmg`, `.ipa`, `.apk`, `.zip`, `.tar.gz`, or Docker image) bundles `VoxNexus-ASR-zh-28M-v1` or `VoxNexus-ASR-en-24M-v1` weights. Evaluation, academic research, and personal non-commercial testing are **100% free** under the VoxNexus ASR Community License 1.0; complete instant registration at [`voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register) before commercial deployment.

---

## 1. Repository Layout & 6-Platform Release Matrix

Each target platform lives in its own **self-contained top-level directory** with zero cross-platform build clutter, dedicated SDK bootstrap scripts, full UI source code, and step-by-step developer documentation:

```text
VoxNexus-ASR-Demo/
├── android/       # Native Android Java + C++17 JNI app (API 24-35, arm64-v8a 16KB-aligned + armeabi-v7a)
├── ios/           # Native iOS/iPadOS SwiftUI app ("VoxNexus OpenASR", ai.voxnexus.openasr, iOS 16.0+)
├── macos/         # Native macOS SwiftUI app ("VoxNexus OpenASR", ai.voxnexus.openasr, macOS 13.0+ Universal)
├── windows/       # Zero-dependency native C++17 Win32 + GDI+ desktop app (VoxNexusOpenASR.exe, x86_64 PE32+)
├── linux/         # Native C++17 GTK3 desktop app (voxnexus-openasr, linux-x64 & linux-arm64, glibc 2.35+)
├── web/           # Personal & intranet Self-Hosted Web Studio (./run-local.sh + multi-arch Docker Compose)
├── docs/          # Real rendered UI screenshots across all 6 platforms (docs/screenshots/*.png)
├── assets/        # Dark/light adaptive VoxNexus vector & PNG brand assets
├── PRIVACY.md     # 100% on-device / self-hosted zero-cloud-upload privacy policy across all 6 platforms
├── NOTICE         # Open-source component attributions
└── LICENSE        # Apache License 2.0
```

### Official `v0.1.0` Distribution Matrix & SHA-256 Checksums

| Directory | Application / Target | OS & CPU Architecture | Distribution Channels & Release Artifacts (`v0.1.0`) | Illustrated Guide |
| --- | --- | --- | --- | --- |
| **[`macos/`](macos/)** | `VoxNexus OpenASR`<br>(`ai.voxnexus.openasr`) | macOS `13.0+` Universal<br>Apple Silicon (`arm64`) + Intel (`x86_64`) | **Recommended (Notarized DMG)**: `VoxNexus-OpenASR-v0.1.0-macos-universal.dmg` (`9.88 MiB`, permanent standalone install)<br>`SHA-256: e6aff39d0676c8b91a5221ca8a29f86fb7a8805a923ccac2839890ea88b19b86`<br>**Optional TestFlight**: [`testflight.apple.com/join/jUEGs7RE`](https://testflight.apple.com/join/jUEGs7RE) (`Build 5`) | [`macos/README.md`](macos/README.md) |
| **[`ios/`](ios/)** | `VoxNexus OpenASR`<br>(`ai.voxnexus.openasr`) | iOS / iPadOS `16.0+`<br>`iphoneos` (`arm64`) + Simulator | **Recommended (1-Tap TestFlight)**: **[`Join iOS TestFlight Public Beta`](https://testflight.apple.com/join/jUEGs7RE)** (`Build 3`)<br>**Alternative (Unsigned IPA)**: `VoxNexus-OpenASR-v0.1.0-ios-unsigned.ipa` (`5.82 MiB`, TrollStore / Sideload)<br>`SHA-256: 6555c3da47dbad73fb73da35e93cd147a1cda8ce0a399beca361e8fda1a7b0c7` | [`ios/README.md`](ios/README.md) |
| **[`android/`](android/)** | `VoxNexus ASR`<br>(`ai.voxnexus.asr.demo`) | Android `7.0+` (`API 24-35`)<br>`arm64-v8a` (16 KB) + `armeabi-v7a` | `VoxNexus-ASR-Android-v0.1.0.apk` (`6.78 MiB`, V2+V3 Signed)<br>`SHA-256: 999d9637a3badb5bb49c596372fdde45759a518e9ee9af72f520a1c181a543d9` | [`android/README.md`](android/README.md) |
| **[`windows/`](windows/)** | `VoxNexusOpenASR.exe`<br>(Native Win32 + GDI+) | Windows `10 / 11` `x86_64` `PE32+`<br>*(Zero `.NET` / VC++ Redist DLLs)* | `VoxNexus-OpenASR-v0.1.0-windows-x64.zip` (`5.90 MiB`)<br>`SHA-256: 0fa6cdc9aa85e512555b63e4f9c482dc4157c148260119975b7d23548f80d3ec` | [`windows/README.md`](windows/README.md) |
| **[`linux/`](linux/)** | `voxnexus-openasr`<br>(Native GTK3 Desktop) | Linux `x86_64` & `arm64`<br>(`glibc 2.35+` / Ubuntu 22.04+) | `VoxNexus-OpenASR-v0.1.0-linux-x64.tar.gz` (`5.26 MiB`)<br>`SHA-256: a392ea4ac0a1e66656912cccc30b5bd283131b7206a481ce034f5506585e4a39`<br>`VoxNexus-OpenASR-v0.1.0-linux-arm64.tar.gz` (`4.91 MiB`)<br>`SHA-256: c16c399b6708b4bbdf45392c95b5fc6f099432677861b45af26e6c43b8d04d60` | [`linux/README.md`](linux/README.md) |
| **[`web/`](web/)** | `VoxNexus OpenASR`<br>Self-Hosted Web Studio | Local `macOS` / `Linux` (`ctypes`)<br>+ `linux/amd64` & `arm64` Docker | **Local**: `cd web && ./run-local.sh` (`127.0.0.1:7860`)<br>**Intranet**: `docker compose -f web/docker-compose.yml up -d`<br>**Cloud**: [`huggingface.co/spaces/voxnexusai/voxnexus-asr-demo`](https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo) | [`web/README.md`](web/README.md) |

---

## 2. Step-by-Step User Guide: Hugging Face Model Unlock & Commercial Registration

Because every binary in this repository ships **zero bundled ASR weights** (`< 10 MiB` installers across all platforms), you only need to unlock and import the compact 8-bit MNN weights once:

### Step 1 — Free Evaluation vs. Commercial License Registration

1. **Free Evaluation & Academic Research**: Personal testing, evaluation, benchmarking, and academic research require **no fee and no manual approval** under the **VoxNexus ASR Community License 1.0**.
2. **Commercial Deployment Registration**: Before shipping `VoxNexus-ASR` weights inside a commercial product, enterprise app, or paid service, complete instant registration at **[`https://voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register)** (also linked directly inside every app's **Model Manager** and **Licenses & Privacy** screen).

### Step 2 — Unlock Gated Single-File `.zip` Weights on Hugging Face

Sign in to Hugging Face and submit the one-time gated access form on the model repository you need:
- **Chinese (`28M`, `29.51 MiB` single `.zip`)**: [`https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) -> download `VoxNexus-ASR-zh-mnn.zip`
- **English (`24M`, `24.50 MiB` single `.zip`)**: [`https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) -> download `VoxNexus-ASR-en-mnn.zip`

### Step 3 — Load Weights via Any of the 4 Built-in Import Channels

Every client (`Android`, `iOS`, `macOS`, `Windows`, `Linux`, and `Self-Hosted Web`) includes an integrated **Model Manager** supporting four consistent import workflows while automatically preserving companion `LICENSE` and `NOTICE` files:

1. **Channel 1 — Single-File `.zip` Import *(Recommended — No Token Needed)***: Download `VoxNexus-ASR-{zh,en}-mnn.zip` in your browser and select/drop the `.zip` directly inside the app (verified with CRC-32 + Zip-Slip protection).
2. **Channel 2 — Direct In-App `HF_TOKEN` Download**: Paste a Read-scoped Hugging Face token (`hf_...` from [`huggingface.co/settings/tokens`](https://huggingface.co/settings/tokens)) to fetch and auto-extract gated weights over HTTPS.
3. **Channel 3 — Unzipped Folder or Loose Files Picker**: Point to an unzipped directory or select `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, and `tokens.txt` (browser duplicate suffixes like `encoder (1).mnn` are normalized automatically).
4. **Channel 4 — Local Drop-Folder / Volume Scan**: Place files directly into the platform's local `models/{zh,en}` directory (or Docker `- ./models:/models:ro` volume) and click **Scan / Rescan**.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/macos_model_manager.png" alt="macOS Model Manager & Commercial License Portal" width="100%">
      <br>
      <strong>macOS — Model Manager &amp; Commercial Registration</strong>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/windows_model_manager.png" alt="Windows Win32 Model Manager & WinHTTP HF_TOKEN Importer" width="100%">
      <br>
      <strong>Windows (Win32) — 4-Way Local &amp; <code>WinHTTP</code> Model Manager</strong>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/linux_model_manager.png" alt="Linux GTK3 Model Manager" width="100%">
      <br>
      <strong>Linux (GTK3) — 4-Way Local &amp; XDG Model Manager</strong>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/ios_model_manager.png" alt="iOS Model Manager" width="52%">
      <img src="docs/screenshots/android_model_import.png" alt="Android Commercial Registration & Model Notice" width="45%">
      <br>
      <strong>iOS &amp; Android — Gated Model Import &amp; Commercial Notice</strong>
    </td>
  </tr>
</table>

---

## 3. Illustrated 6-Platform Streaming & Telemetry Gallery

Once models are loaded, every platform runs **live `60 ms` (`960`-sample) microphone streaming**, **simulated `60 ms` WAV streaming**, and **`Silero VAD`-segmented offline file transcription** on the **exact same `.mnn` model directory**, displaying real-time **RTF**, **First-Token Latency (`TTFT`)**, **Physical Memory (`phys_footprint` / `PSS` / `WorkingSet`)**, and **Process CPU %**:

### Desktop Native Clients (`macOS`, `Windows`, `Linux`)

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/macos_zh_stream.png" alt="macOS Native SwiftUI Chinese Streaming" width="100%">
      <br>
      <strong>macOS (<code>VoxNexus OpenASR</code> Universal) — Chinese <code>60 ms</code> Stream</strong>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/macos_en_stream.png" alt="macOS Native SwiftUI English Streaming" width="100%">
      <br>
      <strong>macOS (<code>VoxNexus OpenASR</code> Universal) — English <code>60 ms</code> Stream</strong>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/windows_zh_stream.png" alt="Windows Native Win32 Chinese Streaming" width="100%">
      <br>
      <strong>Windows 10/11 (Native Win32 + GDI+) — Chinese <code>60 ms</code> Stream</strong>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/linux_zh_stream.png" alt="Linux Native GTK3 Chinese Streaming" width="100%">
      <br>
      <strong>Linux <code>x64 / arm64</code> (Native GTK3) — Chinese <code>60 ms</code> Stream</strong>
    </td>
  </tr>
</table>

### Mobile Native Clients (`iOS` & Physical `Android`)

<table>
  <tr>
    <td width="25%" align="center">
      <img src="docs/screenshots/ios_zh_stream.png" alt="iOS Native SwiftUI Chinese Streaming" width="100%">
      <br>
      <strong>iOS — ZH Stream</strong>
    </td>
    <td width="25%" align="center">
      <img src="docs/screenshots/ios_en_stream.png" alt="iOS Native SwiftUI English Streaming" width="100%">
      <br>
      <strong>iOS — EN Stream</strong>
    </td>
    <td width="25%" align="center">
      <img src="docs/screenshots/android_zh_stream.png" alt="Android Real Device Chinese Streaming" width="100%">
      <br>
      <strong>Android — ZH Stream</strong>
    </td>
    <td width="25%" align="center">
      <img src="docs/screenshots/android_en_stream.png" alt="Android Real Device English Streaming" width="100%">
      <br>
      <strong>Android — EN Stream</strong>
    </td>
  </tr>
</table>

### Personal & Intranet Self-Hosted Web Studio (`web/`)

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/web_selfhosted_zh.png" alt="Self-Hosted Web Studio Chinese Streaming" width="100%">
      <br>
      <strong>Self-Hosted Web Studio — Chinese <code>60 ms</code> Streaming + Model Setup</strong>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/web_selfhosted_en.png" alt="Self-Hosted Web Studio English Streaming" width="100%">
      <br>
      <strong>Self-Hosted Web Studio — English <code>60 ms</code> Streaming + Telemetry HUD</strong>
    </td>
  </tr>
</table>

---

## 4. Unified Architecture & Self-Hosted Web Deployment Options

```mermaid
flowchart LR
    HF["Hugging Face Gated Models (voxnexusai/VoxNexus-ASR-zh-28M-v1 & en-24M-v1)"]
    IMP["4-Way Zero-Weight Importer (.zip / HF_TOKEN / Folder / Local Volume Scan)"]
    MIC["Live 16 kHz Audio Capture (AVAudioEngine / AudioRecord / WinMM / PulseAudio / Browser Mic)"]
    WAV["Built-in 4.0s & Custom WAV Files"]
    ENG["VoxNexus-sherpa-mnn v0.1.0 C API + Bundled Silero VAD (MIT)"]
    HUD["Real-Time 4-Metric Telemetry HUD (RTF, TTFT/Decode, PSS/WS/phys_footprint, CPU %)"]

    HF --> IMP
    IMP --> ENG
    MIC -->|"60 ms (960-sample) streaming"| ENG
    WAV -->|"60 ms stream OR VAD offline"| ENG
    ENG --> HUD
```

### Personal & Team Self-Hosted Web Deployment (`web/`)

Unlike the multi-baseline public cloud comparison Space ([`voxnexusai/voxnexus-asr-demo`](https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo)), **[`web/`](web/README.md)** is purpose-built for **lightweight personal workstations, home labs, and air-gapped enterprise intranets**:

1. **Option A — 1-Command Local Workstation Launch (`macOS` & `Linux`, Zero Docker Required)**:
   ```bash
   cd web && ./run-local.sh
   ```
   Automatically creates `web/.venv`, verifies `VoxNexus-sherpa-mnn` `v0.1.0` + `silero_vad.mnn` via SHA-256, and serves **`http://127.0.0.1:7860`**.
2. **Option B — Air-Gapped / Team Intranet Docker Compose (`linux/amd64` & `linux/arm64`)**:
   ```bash
   mkdir -p web/models/zh web/models/en && docker compose -f web/docker-compose.yml up --build -d
   ```
   Runs as an isolated non-root container (`uid 1000`); supports read-only host model mounts (`./models:/models:ro`), browser `.zip` drag-and-drop upload, or optional `HF_TOKEN` bootstrap.
3. **Option C — Zero-Install Public Cloud Playground & Space Duplication**:
   Try immediately or duplicate at [`https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo`](https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo).

---

## 5. Measured 6-Platform Performance Summary

> **Measurement Integrity**: All metrics below are real measured end-to-end outputs from packaged client binaries (`Silero VAD` active, `4.00 s` `16 kHz` Chinese and English verification clips) — never cross-platform extrapolations.

| Platform & Client Binary | Hardware & Execution Environment | Chinese Stream `RTF` (`TTFT`) | English Stream `RTF` (`TTFT`) | Cold Load | Process Memory |
| --- | --- | :---: | :---: | :---: | :---: |
| **macOS (`VoxNexus OpenASR.app`)** | Apple Silicon macOS (`arm64` + `x86_64` Universal, `2T`) | **`0.0323`** (`32.2 ms`) | **`0.0259`** (`29.5 ms`) | `46 - 69 ms` | `99.9 - 129.5 MB` (`phys_footprint`) |
| **iOS (`VoxNexus OpenASR.app`)** | `iPhone 17 Pro` Simulator (`arm64`, `2T`)<br>*(Physical `iPhone 16 Pro` A18 Pro engine ref: `RTF 0.0126`)* | **`0.0439`** (`51.4 ms`) | **`0.0410`** (`38.1 ms`) | `58 ms` | `51.8 - 96.9 MB` (`phys_footprint`) |
| **Android (`VoxNexus-ASR-Android.apk`)** | Physical `Samsung Galaxy S25 Ultra` (`Snapdragon 8 Elite`, `2T`)<br>Physical `TECNO CN7c` (`Dimensity 7300`, Android 16, `4T`)<br>Physical `TECNO POP 7` (`SC9863A` 32-bit `armeabi-v7a`, `4T`) | **`0.0187`**<br>**`0.0619`**<br>**`0.5508`** | **`0.0170`**<br>**`0.0501`**<br>**`0.5063`** | `57 ms`<br>`115 - 133 ms`<br>`746 - 790 ms` | `119 - 124 MB` (`PSS`)<br>`159 - 188 MB` (`PSS`)<br>`90 - 97 MB` (`PSS`) |
| **Linux `x86_64` (`voxnexus-openasr`)** | Bare-Metal Ubuntu 24.04.4 `x86_64` (`Intel Core i7-13700H`, `2T`) | **`0.0376`** (`41.9 ms`) | **`0.0321`** (`37.3 ms`) | `42.6 - 62.9 ms` | `102.4 - 111.2 MB` (`smaps Pss`) |
| **Linux `arm64` (`voxnexus-openasr`)** | Native Ubuntu 22.04 `arm64` (`ARM Cortex-X925 aarch64`, `2T`) | **`0.0487`** (`54.1 ms`) | **`0.0452`** (`51.3 ms`) | `42.1 - 59.9 ms` | `137.8 - 148.2 MB` (`smaps Pss`) |
| **Windows `x86_64` (`VoxNexusOpenASR.exe`)** | `PE32+` `x86_64` executed via `Wine64 9.22` on bare-metal `i7-13700H` (`2T`) | **`0.0725`** (`74.7 ms`) | **`0.0599`** (`65.0 ms`) | `76.8 - 102.5 ms` | `136.6 - 145.5 MB` (`WorkingSet`) |
| **Self-Hosted Web (`web/app.py`)** | Local Python `ctypes` + `libsherpa-mnn-c-api.dylib` (`macos-arm64`, `2T`) | **`0.0188`** (`26.9 ms`) | **`0.0213`** (`25.5 ms`) | `118 - 132 ms` | `230.7 - 252.5 MB` *(incl. Gradio)* |

---

## 6. Quick-Build & Packaging Commands by Platform

```bash
# 1. macOS (macOS 13.0+ Universal arm64 + x86_64 Xcode app & DMG)
cd macos && ./scripts/fetch-prebuilt-sdk.sh && open VoxNexusOpenASR.xcodeproj
cd macos && ./scripts/build-macos-dmg.sh

# 2. iOS (iOS 16.0+ Xcode app & TrollStore / sideload unsigned IPA)
cd ios && ./scripts/fetch-prebuilt-sdk.sh && open VoxNexusOpenASR.xcodeproj
cd ios && ./scripts/build-unsigned-ipa.sh

# 3. Android (API 24-35 arm64-v8a 16KB-aligned + armeabi-v7a APK)
cd android && ./scripts/fetch-prebuilt-sdk.sh && ./gradlew assembleDebug

# 4. Linux (Ubuntu 22.04+ native GTK3 desktop app for x64 & arm64)
cd linux && USE_DOCKER=1 TARGET_ARCH=x64 ./scripts/build-linux-package.sh
cd linux && USE_DOCKER=1 TARGET_ARCH=arm64 ./scripts/build-linux-package.sh

# 5. Windows (Zero-dependency Win32 + GDI+ x86_64 PE32+ .zip)
cd windows && USE_DOCKER=1 ./scripts/build-windows-package.sh

# 6. Personal / Intranet Self-Hosted Web Studio (macOS, Linux, or Docker)
cd web && ./run-local.sh
```

---

## 7. Community, Security & License

- **Bug Reports & Questions**: Open an issue on GitHub Issues.
- **Security Disclosures**: Report privately to **`developer@voxnexus.ai`**.
- **License Summary**:
  - **Client & Web Studio Source Code (`android/`, `ios/`, `macos/`, `windows/`, `linux/`, `web/`)**: [Apache License 2.0](LICENSE) (`Copyright 2026 VoxNexus`)
  - **Inference Engine (`VoxNexus-sherpa-mnn`, `alibaba/MNN 3.6.2`, `sherpa-mnn`)**: Apache License 2.0 (see [`NOTICE`](NOTICE))
  - **Bundled Voice Activity Detector (`silero_vad.mnn`)**: MIT License
  - **VoxNexus-ASR Model Weights** *(not bundled in repo or binaries)*: VoxNexus ASR Community License 1.0 ([`voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register))

---

## 8. Citation

```bibtex
@software{voxnexus_asr_2026,
  title  = {VoxNexus-ASR: Lightweight On-Device Streaming and Offline Speech Recognition Models and MNN Runtime},
  author = {{VoxNexus Team}},
  year   = {2026},
  url    = {https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn},
  note   = {Models: https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1 and https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1; Live Demo: https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo; Client Demos: https://github.com/VoxNexusAI/VoxNexus-ASR-Demo}
}
```
