# Changelog (`android/`)

All notable changes to the Android reference client (`android/`) in `VoxNexusAI/VoxNexus-ASR-Demo` are documented in this file.

## [v0.1.0] - 2026-12-02

### Added
- Official Android reference client (`android/`, `ai.voxnexus.asr.demo`) inside [`VoxNexusAI/VoxNexus-ASR-Demo`](https://github.com/VoxNexusAI/VoxNexus-ASR-Demo), built on the `VoxNexus-sherpa-mnn` C API (`arm64-v8a` 16 KB page-aligned & `armeabi-v7a` universal APK) with Android 15/16 `WindowInsets` edge-to-edge safe-area support.
- **Zero-Weight APK & Hugging Face Gated Registration Funnel**:
  - First-launch commercial registration & evaluation notice dialog with direct links to `https://voxnexus.ai/community-license/register` and `https://huggingface.co/voxnexusai`.
  - Single-model selector (`VoxNexus-ASR-zh` / `VoxNexus-ASR-en`) supporting 1-click browser download of single-file `VoxNexus-ASR-{zh,en}-mnn.zip` bundles, authenticated `HF_TOKEN` auto-extract download, SAF folder picker (`Select Model Folder`), multi-select loose file picker (`Select Loose Files` for root `Downloads/`), and `adb push` directory scan (preserving `LICENSE` and `NOTICE` alongside `.mnn` files).
- **Dual Transcription Modes with Open-Source `Silero VAD` (MIT)**:
  - Live 16 kHz `AudioRecord` microphone streaming transcription + streaming sample playback with real-time `Silero VAD` voice activity endpointing.
  - Offline `.wav` file transcription (1-tap built-in 4s Chinese/English samples + Android SAF file picker) with `Silero VAD` speech segmentation.
- **4-Metric Real-Time Telemetry HUD**:
  - Displays live **RTF**, **First-Token / Whole-Segment Latency (ms)**, **Process PSS Memory (MB)** (`Debug.getPss()`), and **Normalized Process CPU (%)** (`/proc/self/stat`).
- **Compliance & Transparency**:
  - In-app scrollable **Licenses & Privacy** screen (`LicenseActivity`), `PRIVACY.md`, `NOTICE`, `licenses/mnn-sherpa-third-party.txt`, and unified CycloneDX 1.5 SBOM (`VoxNexus-ASR-Demo-v0.1.0.cdx.json`).
