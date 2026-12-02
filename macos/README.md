# VoxNexus OpenASR for macOS (`macos/`)

**Standalone native macOS SwiftUI reference application (`VoxNexus OpenASR`, Bundle ID `ai.voxnexus.openasr`, macOS 13.0+ Universal `arm64` + `x86_64`) for 100% on-device streaming and offline speech recognition powered by [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) `v0.1.0` and MIT-licensed [`Silero VAD`](https://github.com/snakers4/silero-vad).**

- **Xcode Project**: `macos/VoxNexusOpenASR.xcodeproj` (Scheme: `VoxNexusOpenASR`)
- **Deployment Target**: `macOS 13.0+` (Universal binary: Apple Silicon `arm64` + Intel `x86_64`)
- **Chinese Model (`.zip` `29.51 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1>
- **English Model (`.zip` `24.50 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1>
- **Commercial License Registration**: <https://voxnexus.ai/community-license/register>

---

## 1. Dual-Track macOS Distribution Strategy

`VoxNexus OpenASR` (`ai.voxnexus.openasr`) supports both Mac App Store distribution and standalone universal `.dmg` downloads:

| Track | Channel & Artifact | Target Users & Signing Profile |
| --- | --- | --- |
| **Track A: Official Store** | **Mac App Store & TestFlight**<br>(`ai.voxnexus.openasr` Universal App record) | Zero-setup installation for macOS users; ships with `Config/VoxNexusOpenASR-AppStore.entitlements` (App Sandbox enabled), opaque RGB `AppIcon.appiconset` (`16 px` to `1024 px`), `PrivacyInfo.xcprivacy`, and `ITSAppUsesNonExemptEncryption = false`. |
| **Track B: Open-Source Release** | **GitHub Releases**<br>`VoxNexus-OpenASR-v0.1.0-macos-universal.dmg` (`9.7 MB`, `SHA-256: 98e2d3331c39075bcd3062e2dd484bc743ec0617b27ac83b5ded338ae7c5fcc7`) | Drag-and-drop universal (`arm64` + `x86_64`) `.app` disk image built via `./scripts/build-macos-dmg.sh` using `Config/VoxNexusOpenASR-Direct.entitlements` (supports Developer ID signing + `notarytool` notarization, as well as out-of-the-box local ad-hoc builds and headless CLI benchmark flags). |

---

## 1.5 Visual App Overview & Illustrated User Guide

### Step 1 — Unlocking Gated Models on Hugging Face & Commercial Registration

Neither this repository nor `VoxNexus-OpenASR-v0.1.0-macos-universal.dmg` bundles ASR model weights. Click **`Manage Models`** in the top toolbar of **`VoxNexus OpenASR`** to open the desktop **Model Manager** sheet:

1. **Free Evaluation vs. Commercial Registration**: Evaluation, academic research, and non-commercial desktop use are free under the **VoxNexus ASR Community License 1.0**. Commercial product integration requires instant registration at [`https://voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register) (available directly via **`Commercial License Portal`**).
2. **Unlock Gated Repositories Once on Hugging Face**: Click **`Open Hugging Face Repo`** to visit [`voxnexusai/VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) (`29.51 MiB`) and [`voxnexusai/VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) (`24.50 MiB`), and submit the gated access form once.
3. **Install Weights via Any of 4 Desktop Channels** (stored in `~/Library/Application Support/VoxNexusOpenASR/models/{zh,en}/` with companion `LICENSE` and `NOTICE` files):
   - **Channel 1 — Import Single-File `.zip` Bundle *(Recommended — No Token Needed)***: Download `VoxNexus-ASR-zh-mnn.zip` or `VoxNexus-ASR-en-mnn.zip` in any browser and click **`Select VoxNexus-ASR-{zh,en}-mnn.zip ...`** (pure-C `<zlib.h>` CRC-32 verified extraction).
   - **Channel 2 — Download Directly with `HF_TOKEN`**: Paste a Read-scoped Hugging Face token (`hf_...`) and click **`Download`** (includes guided HTTP `401`/`403` gate diagnostics).
   - **Channel 3 — Import Unzipped Folder or Loose Files**: Click **`Select Folder...`** or **`Select Loose Files...`** to pick `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, and `tokens.txt` (browser duplicate suffixes like `encoder (1).mnn` are normalized automatically).
   - **Channel 4 — Finder Drop Folder**: Copy files or `.zip` bundles into `~/Documents/VoxNexusOpenASR/models/{zh,en}` and click **`Scan Local Folder`**.

<div align="center">
  <img src="../docs/screenshots/macos_model_manager.png" alt="VoxNexus OpenASR macOS — Manage Models & Commercial Registration Sheet" width="84%">
  <p><em>VoxNexus OpenASR for macOS — Manage Models sheet showing Gated Model Access &amp; Commercial Registration alongside all 4 local and Hugging Face import channels.</em></p>
</div>

### Step 2 — Running Live Streaming (`60 ms`) & Offline Speech Recognition

Select **`Chinese (ZH-28M)`** or **`English (EN-24M)`**, toggle between **`Streaming (60 ms)`** and **`Offline File`**, choose **`1T` / `2T` / `4T`** CPU threads, and click **`Start Live Mic`** (`CoreAudio` `AVAudioEngine` live capture), **`Sample (4.0s)`**, or **`Stream WAV...` / `Select WAV File...`**. The 4-metric desktop telemetry HUD reports:

- **`RTF` (Real-Time Factor)**: `compute_ms / audio_ms` (`< 1.0` means faster than real time; `0.0323` = `31x` real-time speed).
- **`FIRST TOKEN (TTFT)` / `DECODE LATENCY`**: Milliseconds to first streaming hypothesis (`TTFT`), or total `Silero VAD` segmentation + decode latency in offline file mode.
- **`MEMORY (PHYS)`**: Live macOS Mach `task_info(TASK_VM_INFO)` `phys_footprint` in `MB`.
- **`CPU LOAD`**: Active process thread CPU `%` sampled via Mach `task_threads`.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="../docs/screenshots/macos_zh_stream.png" alt="VoxNexus OpenASR macOS — Chinese 60 ms Streaming Recognition" width="100%">
      <br>
      <strong>Chinese <code>60 ms</code> Streaming + 4-Metric HUD (<code>VoxNexus-ASR-zh-28M-v1</code>)</strong>
    </td>
    <td width="50%" align="center">
      <img src="../docs/screenshots/macos_en_stream.png" alt="VoxNexus OpenASR macOS — English 60 ms Streaming Recognition" width="100%">
      <br>
      <strong>English <code>60 ms</code> Streaming + 4-Metric HUD (<code>VoxNexus-ASR-en-24M-v1</code>)</strong>
    </td>
  </tr>
</table>

---

## 2. Application Architecture

`macos/` is completely self-contained: `macos/scripts/fetch-prebuilt-sdk.sh` downloads only the `macos-arm64` and `macos-x64` `v0.1.0` SDK tarballs, merges static libraries via `xcrun libtool -static`, creates a fat `arm64 + x86_64` archive via `xcrun lipo`, and injects `Headers/module.modulemap` so Swift imports `VoxNexusSherpaMnn` directly:

```mermaid
flowchart TD
    UI["SwiftUI Desktop Layer (VoxNexusOpenASRApp / ContentView / SheetsView / AppViewModel)"]
    REPO["ModelRepository.swift (Zero Bundled ASR Weights · 4 Import Channels + Companion LICENSE/NOTICE)"]
    AUDIO["AudioCaptureService.swift (CoreAudio AVAudioEngine 48/44.1 kHz -> 16 kHz Mono Converter)"]
    BRIDGE["SherpaMnnBridge.swift (Swift Actor Binding import VoxNexusSherpaMnn Universal XCFramework)"]
    VAD["Bundled Silero VAD (Resources/silero_vad.mnn · MIT Speech Endpointing & Segmentation)"]
    SYS["AppleSysHelpers.c (Mach TASK_VM_INFO phys_footprint, Thread CPU %, Pure-C zlib ZIP Extractor)"]

    UI --> REPO
    UI --> AUDIO
    UI --> BRIDGE
    REPO -->|"vn_extract_zip_archive (<zlib.h> CRC-32)"| SYS
    AUDIO -->|"960-sample (60 ms) Float32 frames"| BRIDGE
    BRIDGE --> VAD
    BRIDGE -->|"TelemetrySnapshot"| SYS
```

### Module-by-Module File Reference

| File Path | Responsibility |
| --- | --- |
| `scripts/fetch-prebuilt-sdk.sh` | Verifies SHA-256 checksums of `macos-arm64` and `macos-x64` `v0.1.0` SDKs, merges static `.a` archives into universal `macos-arm64_x86_64/libVoxNexusSherpaMnn.a`, adds `module.modulemap`, and stages `third_party/VoxNexusSherpaMnn.xcframework`. |
| `scripts/build-macos-dmg.sh` | Builds Universal (`arm64 + x86_64`) Release `VoxNexusOpenASR.app`, verifies zero bundled ASR weights, supports optional `DEVELOPER_ID_APP` + `notarytool` notarization, and packages `VoxNexus-OpenASR-v0.1.0-macos-universal.dmg` + `.sha256`. |
| `Config/VoxNexusOpenASR-Direct.entitlements` | Default direct-distribution entitlements (`app-sandbox = false`, `audio-input = true`, `network.client = true`). |
| `Config/VoxNexusOpenASR-AppStore.entitlements` | Mac App Store / TestFlight sandbox entitlements (`app-sandbox = true`, `files.user-selected.read-only = true`). |
| `Config/Info.plist` & `PrivacyInfo.xcprivacy` | App metadata (`VoxNexus OpenASR`, `ITSAppUsesNonExemptEncryption = false`, microphone usage description) and Apple Privacy Manifest (`NSPrivacyTracking = false`). |
| `VoxNexusOpenASR/Native/AppleSysHelpers.{h,c}` | Pure C Mach `phys_footprint` memory reader, thread CPU sampler, and Zip-Slip-safe `<zlib.h>` ZIP Central Directory extractor. |
| `VoxNexusOpenASR/Engine/{ModelRepository,AudioCaptureService,SherpaMnnBridge}.swift` | 4-channel model manager, real-time `16 kHz` `AVAudioEngine` downsampler, and C API speech recognizer + `Silero VAD` actor. |
| `VoxNexusOpenASR/UI/{VoxNexusOpenASRApp,AppViewModel,ContentView,SheetsView}.swift` | Resizable desktop SwiftUI interface (`940x700` default), 4-metric HUD, Model Manager & Legal/Privacy sheets, and `--vn-*` CLI E2E automation hooks. |

---

## 3. Step-by-Step Developer Setup & Build Guide

### Prerequisites
- **macOS**: macOS 13.0 Ventura or newer (Apple Silicon `arm64` or Intel `x86_64`)
- **Xcode**: Xcode 15.0 or newer (`export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer` if `xcode-select` points to Command Line Tools)

### Step 1: Fetch & Assemble the Universal macOS XCFramework

```bash
cd macos
./scripts/fetch-prebuilt-sdk.sh
```

Verifies `VoxNexus-sherpa-mnn-v0.1.0-macos-arm64.tar.gz` (`d2b132e447e3db0b4bdd1241ca8170ccdc38c1d3b7b00767e9f2d60bba81c719`) and `VoxNexus-sherpa-mnn-v0.1.0-macos-x64.tar.gz` (`3a7e83b3788c4032483545c3adaec426a8a20ae0574411ba0be37e2daa27ba7f`), assembling `macos/third_party/VoxNexusSherpaMnn.xcframework`.

### Step 2: Open in Xcode or Build from Terminal

- **Open in Xcode**:
  ```bash
  open VoxNexusOpenASR.xcodeproj
  ```
  Select scheme **`VoxNexusOpenASR`** -> destination **`My Mac`** -> press **`Cmd + R`** (works out of the box with local ad-hoc signing `-`, zero developer certificate required).

- **Terminal Universal Build (`arm64 + x86_64`)**:
  ```bash
  xcodebuild -project VoxNexusOpenASR.xcodeproj -scheme VoxNexusOpenASR -sdk macosx -configuration Release ARCHS="arm64 x86_64" ONLY_ACTIVE_ARCH=NO build
  ```

### Step 3: Import Official `.mnn` Model Weights & Run ASR
Click **`Manage Models`** in the top toolbar to install `VoxNexus-ASR-zh-28M-v1` or `VoxNexus-ASR-en-24M-v1` into `~/Library/Application Support/VoxNexusOpenASR/models/{zh,en}/` via any of 4 flows:
1. **Import `.zip` Archive *(Recommended)***: Unlock gated access at [`huggingface.co/voxnexusai`](https://huggingface.co/voxnexusai), download `VoxNexus-ASR-zh-mnn.zip` (`29.51 MiB`) or `VoxNexus-ASR-en-mnn.zip` (`24.50 MiB`), and click **`Select VoxNexus-ASR-{zh,en}-mnn.zip ...`**.
2. **Download with `HF_TOKEN`**: Paste a Read-scoped `hf_...` token and click **`Download`**.
3. **Import Folder / Loose Files**: Pick an unzipped model directory or select `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, and `tokens.txt`.
4. **Finder Drop Folder**: Copy files into `~/Documents/VoxNexusOpenASR/models/{zh,en}/` and click **`Scan Local Folder`**.

### Step 4: Automated CLI Verification (`--vn-*`)

```bash
./build/dmg-work/DerivedData/Build/Products/Release/VoxNexusOpenASR.app/Contents/MacOS/VoxNexusOpenASR --vn-import-zip-zh /path/to/VoxNexus-ASR-zh-mnn.zip --vn-import-zip-en /path/to/VoxNexus-ASR-en-mnn.zip --vn-threads 2 --vn-run all --vn-report ./macos_e2e_report.json --vn-stay-open 0
```

### Step 5: Package Universal `.dmg` (GitHub Release) or Notarize / Archive for Mac App Store

- **Local Ad-Hoc Universal DMG**:
  ```bash
  ./scripts/build-macos-dmg.sh
  ```
- **Developer ID Signed & Apple-Notarized Universal DMG**:
  ```bash
  DEVELOPER_ID_APP="Developer ID Application: Your Org (TEAMID)" NOTARY_KEYCHAIN_PROFILE="voxnexus-notary" ./scripts/build-macos-dmg.sh
  ```
- **Mac App Store Archive (Sandboxed)**:
  ```bash
  xcodebuild -project VoxNexusOpenASR.xcodeproj -scheme VoxNexusOpenASR -sdk macosx -configuration Release -archivePath build/VoxNexusOpenASR-MAS.xcarchive CODE_SIGN_ENTITLEMENTS="Config/VoxNexusOpenASR-AppStore.entitlements" DEVELOPMENT_TEAM=<YOUR_TEAM_ID> CODE_SIGN_STYLE=Automatic archive
  ```

---

## 4. Measured macOS Native App Verification (`Apple Silicon arm64`, `2T`)

Measured directly inside the universal Release `VoxNexusOpenASR.app` (`x86_64` + `arm64`, `Silero VAD` enabled, built-in `4.00 s` `16 kHz` Chinese and English speech samples):

| Test Case (`4.00 s` `16 kHz` WAV) | Model Bundle | Cold Load | First-Token (`TTFT`) | Total Compute | Measured `RTF` | Mach `phys_footprint` | Status |
| --- | --- | :---: | :---: | :---: | :---: | :---: | :---: |
| **`zh-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-zh-28M-v1` | `255.4 ms` (`46.4 ms` warm) | `68.8 ms` (`32.2 ms` warm) | `206.2 ms` (`129.3 ms` warm) | **`0.0516`** (`0.0323` warm) | `107.1 - 129.5 MB` | **PASS** |
| **`zh-offline` (VAD + 1-shot decode)** | `VoxNexus-ASR-zh-28M-v1` | *(shared)* | — | `92.3 ms` | **`0.0231`** | `115.4 MB` | **PASS** |
| **`en-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-en-24M-v1` | `142.2 ms` | `29.5 ms` | `103.5 ms` | **`0.0259`** | `99.9 - 124.5 MB` | **PASS** |
| **`en-offline` (VAD + 1-shot decode)** | `VoxNexus-ASR-en-24M-v1` | *(shared)* | — | `102.2 ms` | **`0.0256`** | `129.3 MB` | **PASS** |

- **Isolated CLI Engine Reference (`Apple Silicon macOS arm64`, `2T`, `AISHELL-100`)**: Pure headless `voxnexus-sherpa-mnn-cli` achieves **`0.0108`** streaming `RTF`, **`0.0109`** offline `RTF`, **`36.5 ms`** cold load, and **`76.4 MiB`** engine physical footprint (`-59.3%` memory vs. upstream `MNN 3.6.2`).
