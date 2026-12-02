# Changelog

All notable changes to `VoxNexus-ASR-Demo` are documented in this file.

## [v0.1.0] - 2026-12-02

### Added
- **Unified 6-Platform Reference Application Repository (`VoxNexusAI/VoxNexus-ASR-Demo`)**: Self-contained per-platform directories (`android/`, `ios/`, `macos/`, `windows/`, `linux/`, `web/`), all powered by [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) `v0.1.0` (`MNN 3.6.2` 8-bit quantized runtime) and MIT-licensed [`Silero VAD`](https://github.com/snakers4/silero-vad), with zero bundled ASR model weights.
- **Native macOS Client (`macos/`, `VoxNexus OpenASR`, `ai.voxnexus.openasr`, macOS 13.0+ Universal `arm64 + x86_64`)**:
  - SwiftUI dark-theme studio, dynamic `AVAudioEngine` + stateful `AVAudioConverter` (`16 kHz` streaming resampler across `44.1/48/96 kHz` hardware mics with `.noDataNow` continuous polyphase filtering), `Silero VAD` right-context endpoint flushing, 4-channel gated/local model manager (`<zlib.h>` ZIP extractor), Mach `phys_footprint` + thread CPU HUD, Apple-notarized Universal `.dmg`, and Mac App Store / TestFlight distribution.
- **Native iOS / iPadOS Client (`ios/`, `VoxNexus OpenASR`, `ai.voxnexus.openasr`, iOS 16.0+)**:
  - SwiftUI dark-theme mobile app (`iphoneos` `arm64` + `iphonesimulator` `arm64/x86_64`), dynamic `AVAudioSession` (`.allowBluetoothHFP`) + stateful `AVAudioConverter` live microphone capture, 4-channel model manager, App Store / TestFlight distribution, and `VoxNexus-OpenASR-v0.1.0-ios-unsigned.ipa` for TrollStore / AltStore / SideStore / Sideloadly.
- **Native Android Client (`android/`, `VoxNexus ASR`, `ai.voxnexus.asr.demo`, Android 7.0+ API 24-35)**:
  - Universal `arm64-v8a` (16 KB page-aligned) + `armeabi-v7a` (32-bit NEON) Java + C++17 JNI app with Android 15/16 `WindowInsets` edge-to-edge safe-area layout, live `AudioRecord` streaming, offline WAV transcription, 4-channel model importer, and 4-metric `/proc` + `Debug.getPss()` HUD.
- **Native Windows Desktop Client (`windows/`, `VoxNexusOpenASR.exe`, Windows 10/11 `x86_64` `PE32+`)**:
  - Zero-dependency C++17 Win32 + GDI+ double-buffered dark-theme desktop application (zero `.NET`, WebView2, VC++ Redistributable, or MinGW runtime DLLs), built-in pure-C RFC 1951 DEFLATE `.zip` extractor (`miniz_tinf.c`), `WinHTTP` TLS `HF_TOKEN` downloader, `WinMM` (`waveInOpen`) live `16 kHz` microphone capture, and `WorkingSet` + `GetProcessTimes` telemetry HUD.
- **Native Linux Desktop Client (`linux/`, `voxnexus-openasr`, `linux-x64` & `linux-arm64`, `glibc 2.35+`)**:
  - Standalone C++17 GTK3 dark-theme desktop application (`DT_RPATH` `$ORIGIN/../lib`), `<zlib.h>` CRC-32-verified `.zip` importer, `curl` `HF_TOKEN` downloader, PulseAudio (`parec`) / ALSA (`arecord`) live `16 kHz` microphone capture, and `/proc/self/smaps_rollup` `Pss` + `/proc/self/stat` CPU HUD.
- **Personal & Intranet Self-Hosted Web Studio (`web/`, `Linux` & `macOS` + Multi-Arch Docker Compose)**:
  - Turnkey Gradio web studio (`web/app.py` + pure-Python `ctypes` `web/mnn_engine.py`) with 1-command local launch (`./run-local.sh`), air-gapped non-root Docker Compose (`docker compose up --build -d`), 4-way model setup (browser `.zip` upload, `HF_TOKEN` download, mounted volume, local folder scan), and illustrated deployment guide alongside the public Hugging Face Space (`https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo`).
