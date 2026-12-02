<div align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="../assets/voxnexus-logo-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="../assets/voxnexus-logo-light.svg">
    <img alt="VoxNexus" src="../assets/voxnexus-logo-light.svg" width="176">
  </picture>
  <p align="center">
    <a href="https://www.voxnexus.ai">Website</a> ·
    <a href="https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo">Public&nbsp;Web&nbsp;Arena</a> ·
    <a href="https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn">C/C++&nbsp;Engine</a> ·
    <a href="https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1">Chinese&nbsp;Model</a> ·
    <a href="https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1">English&nbsp;Model</a> ·
    <a href="https://voxnexus.ai/community-license/register">Commercial&nbsp;License</a>
  </p>
</div>

# VoxNexus OpenASR — Self-Hosted Web Studio (`web/`)

**Turnkey personal and team-intranet Gradio web deployment suite for 100% private streaming (`60 ms`) and offline speech recognition across Linux (`x86_64` & `arm64`) and macOS (`arm64` & `x86_64`), powered directly by [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) `v0.1.0` via Python `ctypes` and MIT-licensed [`Silero VAD`](https://github.com/snakers4/silero-vad).**

- **Self-Hosted Personal Studio (`web/`)**: Launches locally in **1 command** (`./run-local.sh`) or via **Docker Compose** (`docker compose up --build -d`) with zero heavy baseline model dependencies.
- **Live Cloud Multi-Model Arena**: <https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo> ([`VoxNexusAI/VoxNexus-ASR-Space`](https://github.com/VoxNexusAI/VoxNexus-ASR-Space))
- **Chinese Single-File `.zip` (`29.51 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1>
- **English Single-File `.zip` (`24.50 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1>
- **Commercial License Registration**: <https://voxnexus.ai/community-license/register>

> **Free for Evaluation**: Evaluation, academic research, and non-commercial use require no fee or manual approval. Before deploying in a commercial product or internal enterprise service, complete instant registration at [`voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register).

---

## 1. Visual App Overview & Illustrated User Guide

### Step 1 — Unlocking Gated Models on Hugging Face & Commercial Registration

Neither this repository nor the Docker image bundles `VoxNexus-ASR-zh-28M-v1` or `VoxNexus-ASR-en-24M-v1` weights.

1. **Free Evaluation vs. Commercial Registration**: Evaluation, academic research, and personal non-commercial testing are free under the **VoxNexus ASR Community License 1.0**. Commercial deployments require instant registration at [`https://voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register) (or selecting commercial use on the Hugging Face access form).
2. **Unlock Gated Model Repositories Once**: Sign in to Hugging Face, open [`voxnexusai/VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) (`29.51 MiB`) and/or [`voxnexusai/VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) (`24.50 MiB`), and submit the gated access form to unlock instant downloads.
3. **Choose Any of the 4 Built-in Model Import Channels** in the **`Model Setup & Commercial License`** panel on the left side of the Web Studio:
   - **Option 1 — Upload `.zip` Archive in Browser *(Recommended — Zero Server Token Needed)***: Download `VoxNexus-ASR-zh-mnn.zip` or `VoxNexus-ASR-en-mnn.zip` in your browser and drag-and-drop it into **Step 1** of the Web Studio. The server validates all 4 required files (`encoder.mnn`, `decoder.mnn`, `joiner.mnn`, `tokens.txt`) and provisions companion `LICENSE` and `NOTICE` files automatically.
   - **Option 2 — Download Directly with `HF_TOKEN`**: Paste a Read-scoped Hugging Face User Access Token (`hf_...`) from [`huggingface.co/settings/tokens`](https://huggingface.co/settings/tokens) and click **`Download ZH-28M`** or **`Download EN-24M`** (includes guided HTTP `401`/`403` diagnostics if gated access has not been unlocked yet).
   - **Option 3 — Mounted Air-Gapped Volume (`VOXNEXUS_MODELS_DIR`)**: Pre-populate `./models/zh/` and `./models/en/` on the host or mount `- ./models:/models:ro` in Docker for completely offline intranet deployments.
   - **Option 4 — Local Directory Scan**: Enter an unzipped model folder path on your workstation (browser duplicate suffixes such as `encoder (1).mnn` are normalized automatically) and click **`Scan Models`**.

<div align="center">
  <img src="../docs/screenshots/web_selfhosted_zh.png" alt="VoxNexus OpenASR Self-Hosted Web Studio — 4-Way Model Setup & Chinese Streaming Recognition" width="96%">
  <p><em>VoxNexus OpenASR Self-Hosted Web Studio showing the 4-Way Model Setup &amp; Commercial License panel alongside real-time 60 ms Chinese streaming recognition.</em></p>
</div>

### Step 2 — Running Live Streaming (`60 ms`) & Offline Speech Recognition

Once `ZH-28M` or `EN-24M` displays **`Ready`** in the green status badge:

1. **Select Language, Mode & CPU Threads**: Pick **`Chinese (ZH-28M)`** or **`English (EN-24M)`**, choose **`Streaming (60 ms)`** (causal `960`-sample chunk decoding with real-time `Silero VAD`) or **`Offline File`** (`Silero VAD` speech segmentation + whole-segment decoding sharing the exact same `.mnn` weights), and select **`1T`**, **`2T`**, or **`4T`** CPU threads.
2. **Speak, Upload, or Run Built-in `4.0 s` Verification Clips**: Record directly from your browser microphone, upload any `.wav`/audio clip (automatically normalized in memory to `16 kHz` mono `float32` with zero disk retention), or click **`4.0s Chinese Sample`** / **`4.0s English Sample`** for instant one-click verification.
3. **Inspect the 4-Metric Real-Time Telemetry HUD**:
   - **`RTF` (Real-Time Factor)**: `total_compute_ms / audio_duration_ms` (`< 1.0` means faster than real time; `0.02` = `50x` real-time speed).
   - **`FIRST TOKEN (TTFT)` / `DECODE LATENCY`**: Milliseconds until the first non-empty streaming hypothesis is emitted (or total VAD + segment decode latency in offline mode).
   - **`MEMORY (RSS)`**: Live server process physical footprint in `MB` (read from `/proc/self/smaps_rollup` `Pss`/`Rss` on Linux and `getrusage` on macOS).
   - **`COLD LOAD`**: One-time native `SherpaMnnCreateOnlineRecognizer` initialization latency in `ms`.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="../docs/screenshots/web_selfhosted_zh.png" alt="Self-Hosted Web Studio — Chinese 60 ms Streaming" width="100%">
      <br>
      <strong>Chinese Streaming (<code>VoxNexus-ASR-zh-28M-v1</code>, <code>60 ms</code> + Silero VAD)</strong>
    </td>
    <td width="50%" align="center">
      <img src="../docs/screenshots/web_selfhosted_en.png" alt="Self-Hosted Web Studio — English 60 ms Streaming" width="100%">
      <br>
      <strong>English Streaming (<code>VoxNexus-ASR-en-24M-v1</code>, <code>60 ms</code> + Silero VAD)</strong>
    </td>
  </tr>
</table>

---

## 2. Personal & Intranet Self-Hosted Deployment Guide

### Directory Layout

```text
web/
├── app.py                        # Gradio 5/6 dark-slate Self-Hosted Web Studio (4-way model setup + HUD)
├── mnn_engine.py                 # Pure-Python ctypes binding for libsherpa-mnn-c-api.{so,dylib} + Silero VAD
├── requirements.txt              # Minimal Python dependencies (gradio, numpy, soundfile)
├── run-local.sh                  # Turnkey 1-command local launcher (.venv + SHA-256 SDK fetch + server)
├── Dockerfile                    # Multi-arch (linux/amd64 & linux/arm64) non-root container image
├── docker-compose.yml            # Intranet / air-gapped Docker Compose stack (./models:/models:ro)
└── scripts/
    └── fetch-prebuilt-sdk.sh     # Auto-detects OS/arch and stages SHA-256-verified v0.1.0 native SDK
```

### Option A — 1-Command Local Personal Deployment (`macOS` & `Linux`, No Docker Needed)

Requires only **`Python 3.9+`** and `curl`. Works natively on **Apple Silicon / Intel macOS** (`.dylib`) and **`x86_64` / `arm64` Linux** (`.so`):

```bash
cd web && ./run-local.sh
```

`./run-local.sh` automatically creates `web/.venv`, installs `requirements.txt`, downloads and SHA-256-verifies `VoxNexus-sherpa-mnn-v0.1.0-<platform>.tar.gz` + `silero_vad.mnn` into `web/runtime/`, creates `web/models/{zh,en}`, and starts **`http://127.0.0.1:7860`**.

Common environment overrides:

```bash
# Bind to LAN interface on custom port with pre-downloaded models directory
VOXNEXUS_HOST=0.0.0.0 VOXNEXUS_PORT=8080 VOXNEXUS_MODELS_DIR=/srv/voxnexus-models ./run-local.sh
```

### Option B — Private Team / Intranet Docker Compose (`linux/amd64` & `linux/arm64`)

Deploy as an isolated non-root container on any Linux server, NAS, Raspberry Pi 5 / ARM64 box, or Docker Desktop workstation:

```bash
# 1. Prepare optional host model directories (or upload .zip later in the browser)
mkdir -p web/models/zh web/models/en

# 2. Build and launch on http://127.0.0.1:7860
docker compose -f web/docker-compose.yml up --build -d
```

- **Air-Gapped Read-Only Mounts**: `web/docker-compose.yml` mounts `./models:/models:ro` with `VOXNEXUS_MODELS_DIR=/models`. Even when `/models` is mounted read-only, browser `.zip` uploads and in-app `HF_TOKEN` downloads automatically fall back to writable container cache storage (`/tmp/voxnexus_openasr_cache/models/{zh,en}`).
- **Optional First-Boot Token Bootstrap**: Pass `HF_TOKEN=hf_...` and `VOXNEXUS_AUTO_DOWNLOAD=1` in your environment to pre-pull gated models automatically at container startup.

### Option C — Cloud Zero-Install Demo & Hugging Face Space Duplication

| Deployment Target | Best For | Architecture & Included Engines | Link |
| --- | --- | --- | --- |
| **`web/` (This Directory)** | Personal laptops, private team intranets, air-gapped servers | Lightweight single-engine **`VoxNexus-sherpa-mnn`** (`linux-x64`, `linux-arm64`, `macos-arm64`, `macos-x64`) + `Silero VAD` | `./run-local.sh` / `docker compose up -d` |
| **Public Hugging Face Space** | Zero-install browser evaluation & side-by-side baseline benchmarking | Multi-engine comparison Arena (`VoxNexus-ASR` MNN W8 vs. `sherpa-onnx` Zipformer / Paraformer / SenseVoice baselines) | [`huggingface.co/spaces/voxnexusai/voxnexus-asr-demo`](https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo) |

To duplicate the full multi-baseline comparison Space onto your own Hugging Face account, visit [`https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo`](https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo) (source code at [`VoxNexusAI/VoxNexus-ASR-Space`](https://github.com/VoxNexusAI/VoxNexus-ASR-Space)).

---

## 3. Measured `web/` Python `ctypes` C-API Verification (`macos-arm64`, `2T`)

Measured end-to-end through `web/mnn_engine.py` (`libsherpa-mnn-c-api.dylib` + `libMNN.dylib` loaded via `RTLD_GLOBAL`, `Silero VAD` active, built-in `4.00 s` `16 kHz` Chinese and English speech samples):

| Verification Case (`4.00 s` `16 kHz` WAV) | Model Bundle | Cold Load | First-Token (`TTFT`) | Total Compute | Measured `RTF` | Process RSS | Status |
| --- | --- | :---: | :---: | :---: | :---: | :---: | :---: |
| **`zh-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-zh-28M-v1` | `132.0 ms` | `26.9 ms` | `75.1 ms` | **`0.0188`** | `230.7 MB` | **PASS** |
| **`zh-offline` (VAD + 1-shot decode)** | `VoxNexus-ASR-zh-28M-v1` | *(shared)* | — | `63.1 ms` | **`0.0158`** | `230.7 MB` | **PASS** |
| **`en-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-en-24M-v1` | `118.1 ms` | `25.5 ms` | `85.3 ms` | **`0.0213`** | `252.5 MB` | **PASS** |
| **`en-offline` (VAD + 1-shot decode)** | `VoxNexus-ASR-en-24M-v1` | *(shared)* | — | `75.9 ms` | **`0.0190`** | `252.5 MB` | **PASS** |

*(Note: Process RSS includes the Python 3 + NumPy + SoundFile + Gradio web server runtime alongside the native `VoxNexus-sherpa-mnn` recognizer and `Silero VAD` instances.)*

---

## 4. License & Privacy

- **Web Studio Source Code (`web/`)**: [Apache License 2.0](../LICENSE) (`Copyright (c) 2026 VoxNexus`)
- **Native Runtime (`VoxNexus-sherpa-mnn` `v0.1.0`)**: Apache License 2.0 (see [`../NOTICE`](../NOTICE))
- **Voice Activity Detector (`silero_vad.mnn`)**: MIT License
- **ASR Model Weights (`VoxNexus-ASR-zh-28M-v1` & `VoxNexus-ASR-en-24M-v1`, not bundled)**: VoxNexus ASR Community License 1.0 ([Commercial Registration](https://voxnexus.ai/community-license/register))
- **Zero External Telemetry**: All audio normalization, VAD segmentation, and transducer decoding execute locally inside your workstation or private container process (see [`../PRIVACY.md`](../PRIVACY.md)).
