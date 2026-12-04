# VoxNexus OpenASR for Windows (`windows/`)

**Zero-dependency native C++17 Win32 + GDI+ desktop reference application (`VoxNexusOpenASR.exe`, 64-bit `PE32+` `x86_64`, Windows 10 / 11) for 100% on-device streaming (`60 ms` chunks) and offline speech recognition powered by [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) `v0.1.0` (`MNN 3.6.2`) and MIT-licensed [`Silero VAD`](https://github.com/snakers4/silero-vad).**

- **Target Platform**: Windows 10 / Windows 11 `x86_64` (`PE32+` GUI executable — zero `.NET`, WebView2, VC++ Redistributable, or MinGW runtime DLL dependencies)
- **Imported Runtime DLLs**: Only Windows OS system DLLs (`KERNEL32`, `USER32`, `GDI32`, `gdiplus`, `WINMM`, `WINHTTP`, `COMDLG32`, `ole32`, `SHELL32`, `PSAPI`, `msvcrt`) + bundled `libsherpa-mnn-c-api.dll` & `libMNN.dll`
- **Chinese Model (`.zip` `29.51 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1>
- **English Model (`.zip` `24.50 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1>
- **Live Web Playground**: <https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo>
- **Commercial License Registration**: <https://voxnexus.ai/community-license/register>

---

## 1. Application Architecture

`windows/` compiles to a standalone native Win32 Unicode (`wWinMain`) desktop app with custom anti-aliased GDI+ offscreen rendering and a built-in pure-C RFC 1951 DEFLATE extractor (`miniz_tinf.c`), requiring **zero** third-party GUI frameworks or external `zlib1.dll` libraries, and shipping **zero bundled ASR model weights**:

```mermaid
flowchart TD
    UI["Win32 + GDI+ Offscreen Dark UI (src/main_win32.cc · 920x660 Double-Buffered HUD)"]
    MODEL["4-Channel Model Manager (%LOCALAPPDATA%\\VoxNexusOpenASR\\models\\{zh,en})"]
    ZIP["Built-In Pure-C ZIP Extractor (src/miniz_tinf.c · RFC 1951 Inflate + CRC-32 + Zip-Slip Guard)"]
    HTTP["WinHTTP TLS Client (WinHttpSendRequest · Redirect-Safe Gated HF_TOKEN Downloader)"]
    MIC["WinMM Live Audio (waveInOpen 16 kHz 16-bit Mono · 4x 60 ms Ring Buffers)"]
    ENGINE["Sherpa-MNN C API (libsherpa-mnn-c-api.dll + libMNN.dll)"]
    VAD["Bundled Silero VAD (vad\\silero_vad.mnn · MIT)"]
    TELEM["Win32 Telemetry (GetProcessMemoryInfo ASR Avg/Peak, GetProcessTimes & GlobalMemoryStatusEx / GetSystemTimes)"]

    UI --> MODEL
    UI --> MIC
    UI --> ENGINE
    MODEL -->|"GetOpenFileNameW .zip"| ZIP
    MODEL -->|"HF_TOKEN HTTPS"| HTTP
    HTTP --> ZIP
    MIC -->|"960-sample (60 ms) PCM frames"| ENGINE
    ENGINE --> VAD
    ENGINE --> TELEM
```

### Source & Packaging Module Breakdown

| File Path | Responsibility |
| --- | --- |
| `CMakeLists.txt` | CMake build definition (`C11` / `C++17`) supporting both MinGW-w64 cross-compilation (`-municode -mwindows -static -static-libgcc -static-libstdc++` + static `winpthread`) and native Windows MSVC (`/O2 /utf-8`). |
| `src/main_win32.cc` | Native Win32 + GDI+ dark-theme desktop UI, `Manage Models` modal window (`GetOpenFileNameW`, `WinHTTP` TLS gated downloader, `SHBrowseForFolderW`, `%LOCALAPPDATA%` scanner), `waveInOpen` `16 kHz` live microphone capture, RIFF WAVE resampler, 4-metric Windows HUD, `CF_UNICODETEXT` clipboard copy, GDI+ PNG screenshot exporter, and CLI `--autorun` E2E harness. |
| `src/miniz_tinf.{h,c}` | Zero-dependency pure-C RFC 1951 raw DEFLATE decompressor + IEEE 802.3 CRC-32 verifier + UTF-16 (`_wfopen`) Zip-Slip-safe Central Directory `.zip` extractor + CJK `blank_penalty` detector. |
| `scripts/fetch-prebuilt-sdk.sh` | Downloads and SHA-256-verifies `VoxNexus-sherpa-mnn-v0.1.0-windows-x64.tar.gz` (`ec23b527...`) and `silero_vad.mnn` (`2e27263d...`) into `windows/third_party/windows-x64/`. |
| `scripts/build-windows-package.sh` | Cross-compiles `VoxNexusOpenASR.exe` via `x86_64-w64-mingw32-g++-posix`, audits the `PE32+` import table via `x86_64-w64-mingw32-objdump -p` to guarantee zero leaked runtime DLLs, verifies zero bundled ASR `.mnn` weights, and packages `VoxNexus-OpenASR-v0.1.0-windows-x64.zip` + `.sha256`. |

---

## 2. Step-by-Step User Guide

### Quick Launch on Windows 10 / 11 (`x86_64`)

1. Download and extract `VoxNexus-OpenASR-v0.1.0-windows-x64.zip` to any folder (for example `C:\VoxNexus-OpenASR`).
2. Double-click **`VoxNexusOpenASR.exe`** — no installer, administrator privileges, or Visual C++ Redistributable installation is needed.

### Step 1: Unlock Gated Models on Hugging Face & Import Weights

1. Open [`https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) and [`https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) in your browser and submit the gated access form (free for evaluation and academic research under the **VoxNexus ASR Community License 1.0**).
2. Commercial deployments must register at [`https://voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register).
3. Click **`Manage Models`** in the top toolbar to install weights into `%LOCALAPPDATA%\VoxNexusOpenASR\models\{zh,en}\` (automatically preserving companion `LICENSE` and `NOTICE` files) via any of 4 channels:
   - **Channel 1 — Import `.zip` Bundle *(Recommended)***: Download `VoxNexus-ASR-zh-mnn.zip` (`29.51 MiB`) or `VoxNexus-ASR-en-mnn.zip` (`24.50 MiB`) in your browser and click **`Import ZH-28M .zip...`** / **`Import EN-24M .zip...`**.
   - **Channel 2 — Download Directly via `WinHTTP` (`HF_TOKEN`)**: Copy a Read-scoped Hugging Face token (`hf_...` from `https://huggingface.co/settings/tokens`), click **`Paste`**, and click **`Download ZH-28M`** or **`Download EN-24M`**.
   - **Channel 3 — Select Unzipped Model Folder**: Choose a local folder containing `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, and `tokens.txt` via `SHBrowseForFolderW`.
   - **Channel 4 — Local `%LOCALAPPDATA%` Drop Directory**: Place model files or `.zip` bundles into `%LOCALAPPDATA%\VoxNexusOpenASR\models\{zh,en}\` (`Open Drop Folder`) and click **`Rescan Folder`** (or **`Clear Models`** to reset installed weights).

![VoxNexus OpenASR Windows Model Manager](../docs/screenshots/windows_model_manager.png)

### Step 2: Run Streaming (`60 ms`) & Offline Speech Recognition

1. Choose **`Chinese (ZH-28M)`** or **`English (EN-24M)`**, select **`Streaming (60 ms)`** or **`Offline File`**, and pick CPU thread count (**`1T`**, **`2T`**, or **`4T`**). Language, mode, and thread selectors automatically lock while microphone capture or WAV decoding is active and reset run metrics when switched while idle.
2. Click any audio action:
   - **`Start Live Mic`**: Captures real-time `16 kHz` 16-bit mono PCM microphone audio via Windows `waveInOpen` (`60 ms` double/ring-buffered frames) with `Silero VAD` endpointing.
   - **`Sample (4.0s)` / `Transcribe Sample (4.0s)`**: Runs the bundled `4.00 s` `16 kHz` reference speech clip (`samples\sample_zh_16k.wav` or `samples\sample_en_16k.wav`).
   - **`Stream WAV...` / `Select WAV File...`**: Transcribes any local `.wav` file via `GetOpenFileNameW`.
3. Monitor the 4-card Windows telemetry HUD separating isolated ASR inference (`Avg · Peak`) from live `1.0 s` system load: **`RTF`**, **`FIRST TOKEN (TTFT)`** / **`DECODE LATENCY`**, **`ASR MEMORY`** (`GetProcessMemoryInfo` minus Win32 GDI+ UI shell baseline vs. `GlobalMemoryStatusEx` system RAM), and **`ASR CPU LOAD`** (`GetProcessTimes` normalized `0–100%` across `SYSTEM_INFO.dwNumberOfProcessors` cores vs. `GetSystemTimes` `Sys Other` CPU).

#### Chinese Streaming (`60 ms` Chunks + `Silero VAD`)

![VoxNexus OpenASR Windows Chinese Streaming](../docs/screenshots/windows_zh_stream.png)

#### English Streaming (`60 ms` Chunks + `Silero VAD`)

![VoxNexus OpenASR Windows English Streaming](../docs/screenshots/windows_en_stream.png)

---

## 3. Step-by-Step Developer Build & Packaging Guide

### Option A: Reproducible Linux -> Windows `x86_64` Cross-Build (`MinGW-w64` Container)

```bash
cd windows
USE_DOCKER=1 ./scripts/build-windows-package.sh
```

Produces `windows/dist/VoxNexus-OpenASR-v0.1.0-windows-x64.zip` and `.sha256`, verifying via `x86_64-w64-mingw32-objdump -p` that zero MinGW runtime DLLs (`libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`, `zlib1.dll`) are imported.

### Option B: Direct Linux Host Cross-Build (Ubuntu / Debian)

```bash
sudo apt-get update && sudo apt-get install -y build-essential cmake curl zip gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64
cd windows
./scripts/build-windows-package.sh
```

### Automated CLI E2E Verification (PowerShell / `cmd.exe` / `Wine64`)

```powershell
.\VoxNexusOpenASR.exe --import-zip-zh C:\path\to\VoxNexus-ASR-zh-mnn.zip --import-zip-en C:\path\to\VoxNexus-ASR-en-mnn.zip --threads 2 --autorun all --report .\windows_x64_e2e.json --screenshot-zh .\windows_zh_stream.png --screenshot-en .\windows_en_stream.png --screenshot-models .\windows_model_manager.png
```

---

## 4. Measured End-to-End Verification (`Windows x86_64 PE32+` via `Wine64` on `x86_64`, `2T`)

> **Measurement Environment Disclosure**: Per strict benchmark transparency standards, the metrics below were captured by executing the release `PE32+` `x86_64` `VoxNexusOpenASR.exe` + `libsherpa-mnn-c-api.dll` + `libMNN.dll` binary (`v0.1.0`, `MNN 3.6.2` CPU backend, `2` threads, `Silero VAD` enabled) under **`Wine64 9.22` (`amd64-wow64`) on bare-metal `x86_64` hardware (`13th Gen Intel Core i7-13700H`, Ubuntu 24.04.4 LTS)** using the built-in `4.00 s` `16 kHz` Chinese and English reference WAV samples:

| Test Case (`4.00 s` `16 kHz` WAV) | Model Bundle | Environment (`2T`) | Cold Load | First-Token (`TTFT`) | Total Compute | Measured `RTF` | `WorkingSet` (`WS`) | Process CPU | Status |
| --- | --- | --- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`zh-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-zh-28M-v1` | `Windows x86_64 PE32+` (`Wine64` on `i7-13700H`) | `102.5 ms` | `74.7 ms` | `289.9 ms` | **`0.0725`** | `140.0 MB` | `199.3 %` | **PASS** |
| **`zh-offline` (VAD + batch decode)** | `VoxNexus-ASR-zh-28M-v1` | `Windows x86_64 PE32+` (`Wine64` on `i7-13700H`) | *(shared)* | — | `292.0 ms` | **`0.0730`** | `145.5 MB` | `195.2 %` | **PASS** |
| **`en-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-en-24M-v1` | `Windows x86_64 PE32+` (`Wine64` on `i7-13700H`) | `76.8 ms` | `65.0 ms` | `239.4 ms` | **`0.0599`** | `136.6 MB` | `195.6 %` | **PASS** |
| **`en-offline` (VAD + batch decode)** | `VoxNexus-ASR-en-24M-v1` | `Windows x86_64 PE32+` (`Wine64` on `i7-13700H`) | *(shared)* | — | `277.4 ms` | **`0.0693`** | `138.4 MB` | `194.7 %` | **PASS** |

---

## License

Copyright (c) 2026 VoxNexus. Source code in `windows/` is licensed under the **Apache License, Version 2.0** (`../LICENSE`). Bundled `silero_vad.mnn` is licensed under the **MIT License**. Official `VoxNexus-ASR` model weights downloaded separately from `https://huggingface.co/voxnexusai` are governed by the **VoxNexus ASR Community License 1.0**.
