# VoxNexus OpenASR for Linux (`linux/`)

**Standalone native C++17 GTK3 desktop reference application (`voxnexus-openasr`, `linux-x64` & `linux-arm64`, `glibc 2.35+` / Ubuntu 22.04+) for 100% on-device streaming (`60 ms` chunks) and offline speech recognition powered by [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) `v0.1.0` (`MNN 3.6.2`) and MIT-licensed [`Silero VAD`](https://github.com/snakers4/silero-vad).**

- **Target Architectures**: `linux-x64` (`x86_64` AVX2/AVX-512) and `linux-arm64` (`aarch64` ARMv8.2 NEON / `i8mm` / `sdot`)
- **Minimum Runtime Baseline**: `glibc 2.35+` (Ubuntu 22.04 LTS / 24.04 LTS, Debian 12+, Fedora 38+) with `libgtk-3-0`
- **Chinese Model (`.zip` `29.51 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1>
- **English Model (`.zip` `24.50 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1>
- **Live Web Playground**: <https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo>
- **Commercial License Registration**: <https://voxnexus.ai/community-license/register>

---

## 1. Application Architecture

`linux/` is completely self-contained and ships **zero bundled ASR model weights** in source or binary tarballs. Only the lightweight MIT-licensed `silero_vad.mnn` (`2.21 MiB`) and two `4.00 s` `16 kHz` reference WAV clips are packaged under `share/voxnexus-openasr/`:

```mermaid
flowchart TD
    UI["GTK3 Dark-Theme Desktop UI (src/main_gtk.cc · 920x660 HUD & Modal Dialogs)"]
    MODEL["4-Channel Model Manager (~/.local/share/voxnexus-openasr/models/{zh,en})"]
    ZIP["Safe ZIP Extractor (src/zip_extract.c · <zlib.h> CRC-32 & Zip-Slip Guard)"]
    MIC["Live Microphone Pipe (PulseAudio parec / ALSA arecord · 16 kHz s16le 60 ms)"]
    ENGINE["Sherpa-MNN C API Runtime (libsherpa-mnn-c-api.so + libMNN.so · DT_RPATH $ORIGIN/../lib)"]
    VAD["Bundled Silero VAD (share/voxnexus-openasr/vad/silero_vad.mnn · MIT)"]
    TELEM["Linux Kernel Telemetry (/proc/self/smaps_rollup ASR Pss, CLOCK_PROCESS_CPUTIME_ID & /proc/{meminfo,stat})"]

    UI --> MODEL
    UI --> MIC
    UI --> ENGINE
    MODEL -->|"Import .zip / curl HF_TOKEN"| ZIP
    MIC -->|"960-sample (60 ms) PCM chunks"| ENGINE
    ENGINE --> VAD
    ENGINE --> TELEM
```

### Source & Packaging Module Breakdown

| File Path | Responsibility |
| --- | --- |
| `CMakeLists.txt` | CMake build definition (`C11` / `C++17`), linking `gtk+-3.0`, `zlib`, `pthread`, `libsherpa-mnn-c-api.so`, and `libMNN.so` with `DT_RPATH` `$ORIGIN/../lib`, `--disable-new-dtags`, `-Wl,-z,noexecstack`, and `-ffile-prefix-map` path sanitization. |
| `src/main_gtk.cc` | Native GTK3 desktop UI (`GtkCssProvider` dark palette), 4-channel `Manage Models` modal, `Licenses & Privacy` viewer, PulseAudio/ALSA live `16 kHz` microphone pipe, RIFF WAVE resampler, 4-metric Linux `/proc` HUD, Cairo/GdkPixbuf screenshot exporter, and CLI `--autorun` E2E harness. |
| `src/zip_extract.{h,c}` | Pure-C `<zlib.h>` ZIP Central Directory extractor verifying IEEE 802.3 CRC-32 checksums, blocking Zip-Slip path traversal (`..`, leading `/`, `\`), and inferring transducer `blank_penalty` (`0.6` for CJK vocabularies, `0.0` for English BPE). |
| `scripts/fetch-prebuilt-sdk.sh` | Auto-detects `x86_64` vs `aarch64` (or `TARGET_ARCH=x64\|arm64`), downloads and SHA-256-verifies `VoxNexus-sherpa-mnn-v0.1.0-linux-{x64,arm64}.tar.gz` + `silero_vad.mnn` into `linux/third_party/linux-<arch>/`. |
| `scripts/build-linux-package.sh` | Compiles `voxnexus-openasr` inside `ubuntu:22.04` (`glibc 2.35`), audits ELF `DT_RPATH` and non-executable `GNU_STACK`, verifies zero bundled ASR `.mnn` weights, and builds reproducible `--owner=0 --group=0` release tarballs + `.sha256`. |

---

## 2. Step-by-Step User Guide

### Prerequisites (Ubuntu / Debian Desktop)

```bash
sudo apt-get update && sudo apt-get install -y libgtk-3-0 pulseaudio-utils alsa-utils curl fonts-noto-cjk
```

Extract the release tarball for your CPU architecture (`x86_64` or `arm64`) and launch `voxnexus-openasr` directly — `$ORIGIN/../lib` `DT_RPATH` resolves `libsherpa-mnn-c-api.so` and `libMNN.so` automatically with zero `LD_LIBRARY_PATH` configuration:

```bash
tar -xzf VoxNexus-OpenASR-v0.1.0-linux-x64.tar.gz
./VoxNexus-OpenASR-v0.1.0-linux-x64/bin/voxnexus-openasr
```

### Step 1: Unlock Gated Models on Hugging Face & Import Weights

1. Visit [`https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) and [`https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) to unlock free evaluation and academic research access under the **VoxNexus ASR Community License 1.0**.
2. Before any commercial or production deployment, complete commercial license registration at [`https://voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register).
3. Click **`Manage Models`** in the top-right header bar to install weights into `~/.local/share/voxnexus-openasr/models/{zh,en}/` (preserving companion `LICENSE` and `NOTICE` files) using any of 4 channels:
   - **Channel 1 — Import `.zip` Archive *(Recommended)***: Download `VoxNexus-ASR-zh-mnn.zip` (`29.51 MiB`) or `VoxNexus-ASR-en-mnn.zip` (`24.50 MiB`) in your browser and click **`Import ZH-28M .zip...`** / **`Import EN-24M .zip...`**.
   - **Channel 2 — Download with `HF_TOKEN`**: Paste a Read-scoped token (`hf_...` from `https://huggingface.co/settings/tokens`) and click **`Download ZH-28M`** or **`Download EN-24M`**.
   - **Channel 3 — Select Model Folder**: Point to an already-unzipped folder containing `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, and `tokens.txt`.
   - **Channel 4 — Local XDG Drop Directory**: Copy files or `.zip` bundles into `~/.local/share/voxnexus-openasr/models/{zh,en}/` (`Open Drop Folder`) and click **`Rescan`** (or **`Clear Models`** to reset installed weights).

![VoxNexus OpenASR Linux Model Manager](../docs/screenshots/linux_model_manager.png)

### Step 2: Run Streaming (`60 ms`) & Offline Speech Recognition

1. Select **`Chinese (ZH-28M)`** or **`English (EN-24M)`**, choose **`Streaming (60 ms)`** or **`Offline File`**, and pick CPU thread count (**`1T`**, **`2T`**, or **`4T`**). Language, mode, and thread selectors automatically lock while microphone capture or WAV decoding is active and reset run metrics when switched while idle.
2. Choose any audio input action:
   - **`Start Live Mic`**: Streams live `16 kHz` mono PCM in `60 ms` (`960`-sample) chunks via `parec` (PulseAudio / PipeWire) or `arecord` (ALSA) with real-time `Silero VAD` endpointing.
   - **`Sample (4.0s)` / `Transcribe Sample (4.0s)`**: Runs the bundled `4.00 s` `16 kHz` reference utterance (`sample_zh_16k.wav` or `sample_en_16k.wav`).
   - **`Stream WAV...` / `Select WAV File...`**: Opens any local `.wav` file (automatically downmixing stereo and resampling to `16 kHz` if needed).
3. Inspect the 4-card telemetry HUD separating isolated ASR inference (`Avg · Peak`) from live `1.0 s` system load: **`RTF`** (`compute / audio` + cold load), **`FIRST TOKEN (TTFT)`** / **`DECODE LATENCY`** (+ `Silero VAD` segments), **`ASR MEMORY`** (`/proc/self/smaps_rollup` `Pss` minus GTK3 UI shell baseline vs. `/proc/meminfo` system RAM), and **`ASR CPU LOAD`** (`CLOCK_PROCESS_CPUTIME_ID` normalized `0–100%` across `sysconf(_SC_NPROCESSORS_ONLN)` cores vs. `/proc/stat` `Sys Other` CPU).

#### Chinese Streaming (`60 ms` Chunks + `Silero VAD`)

![VoxNexus OpenASR Linux Chinese Streaming](../docs/screenshots/linux_zh_stream.png)

#### English Streaming (`60 ms` Chunks + `Silero VAD`)

![VoxNexus OpenASR Linux English Streaming](../docs/screenshots/linux_en_stream.png)

---

## 3. Step-by-Step Developer Build & Packaging Guide

### Option A: Reproducible `ubuntu:22.04` Container Build (`glibc 2.35` Portable Tarball)

```bash
cd linux
USE_DOCKER=1 TARGET_ARCH=x64 ./scripts/build-linux-package.sh
USE_DOCKER=1 TARGET_ARCH=arm64 ./scripts/build-linux-package.sh
```

Produces `linux/dist/VoxNexus-OpenASR-v0.1.0-linux-{x64,arm64}.tar.gz` and `.sha256`.

### Option B: Local Native Build on Ubuntu 22.04 / 24.04

```bash
sudo apt-get update && sudo apt-get install -y build-essential cmake pkg-config curl libgtk-3-dev zlib1g-dev
cd linux
./scripts/fetch-prebuilt-sdk.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel "$(nproc)"
./build/voxnexus-openasr
```

### Headless Xvfb E2E Verification & Screenshot Capture

```bash
Xvfb :99 -screen 0 1280x900x24 -ac +extension RENDER &
DISPLAY=:99 NO_AT_BRIDGE=1 ./VoxNexus-OpenASR-v0.1.0-linux-x64/bin/voxnexus-openasr --import-zip-zh /path/to/VoxNexus-ASR-zh-mnn.zip --import-zip-en /path/to/VoxNexus-ASR-en-mnn.zip --threads 2 --autorun all --report ./linux_e2e_report.json --screenshot-zh ./linux_zh_stream.png --screenshot-en ./linux_en_stream.png --screenshot-models ./linux_model_manager.png
```

---

## 4. Measured End-to-End Verification (`linux-x64` & `linux-arm64`, `2T`)

All metrics below were measured end-to-end inside the packaged native GTK3 `voxnexus-openasr` binary (`v0.1.0`, `MNN 3.6.2` CPU backend, `2` threads, `Silero VAD` enabled, built-in `4.00 s` `16 kHz` Chinese and English reference WAV samples):

### 4.1 `linux-x64` — Bare-Metal `Ubuntu 24.04.4 LTS x86_64` (`13th Gen Intel Core i7-13700H`, `2T`)

| Test Case (`4.00 s` `16 kHz` WAV) | Model Bundle | Cold Load | First-Token (`TTFT`) | Total Compute | Measured `RTF` | Linux `smaps` `Pss` | Process CPU | Status |
| --- | --- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`zh-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-zh-28M-v1` | `62.9 ms` | `41.9 ms` | `150.5 ms` | **`0.0376`** | `105.0 MB` | `192.1 %` | **PASS** |
| **`zh-offline` (VAD + batch decode)** | `VoxNexus-ASR-zh-28M-v1` | *(shared)* | — | `152.2 ms` | **`0.0380`** | `111.2 MB` | `190.5 %` | **PASS** |
| **`en-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-en-24M-v1` | `42.6 ms` | `37.3 ms` | `128.4 ms` | **`0.0321`** | `102.4 MB` | `194.1 %` | **PASS** |
| **`en-offline` (VAD + batch decode)** | `VoxNexus-ASR-en-24M-v1` | *(shared)* | — | `147.9 ms` | **`0.0370`** | `110.3 MB` | `196.0 %` | **PASS** |

### 4.2 `linux-arm64` — Native `Ubuntu 22.04 arm64` (`ARM Cortex-X925 aarch64`, `2T`)

| Test Case (`4.00 s` `16 kHz` WAV) | Model Bundle | Cold Load | First-Token (`TTFT`) | Total Compute | Measured `RTF` | Linux `smaps` `Pss` | Process CPU | Status |
| --- | --- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **`zh-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-zh-28M-v1` | `59.9 ms` | `54.1 ms` | `194.8 ms` | **`0.0487`** | `139.6 MB` | `194.4 %` | **PASS** |
| **`zh-offline` (VAD + batch decode)** | `VoxNexus-ASR-zh-28M-v1` | *(shared)* | — | `156.9 ms` | **`0.0392`** | `147.2 MB` | `184.8 %` | **PASS** |
| **`en-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-en-24M-v1` | `42.1 ms` | `51.3 ms` | `180.8 ms` | **`0.0452`** | `137.8 MB` | `198.6 %` | **PASS** |
| **`en-offline` (VAD + batch decode)** | `VoxNexus-ASR-en-24M-v1` | *(shared)* | — | `177.3 ms` | **`0.0443`** | `148.2 MB` | `191.7 %` | **PASS** |

---

## License

Copyright (c) 2026 VoxNexus. Source code in `linux/` is licensed under the **Apache License, Version 2.0** (`../LICENSE`). Bundled `silero_vad.mnn` is licensed under the **MIT License**. Official `VoxNexus-ASR` model weights downloaded separately from `https://huggingface.co/voxnexusai` are governed by the **VoxNexus ASR Community License 1.0**.
