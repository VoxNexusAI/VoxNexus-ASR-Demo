# VoxNexus OpenASR for iOS (`ios/`)

**Standalone native iOS & iPadOS SwiftUI reference application (`VoxNexus OpenASR`, Bundle ID `ai.voxnexus.openasr`, iOS 16.0+) for 100% on-device streaming and offline speech recognition powered by [`VoxNexusAI/VoxNexus-sherpa-mnn`](https://github.com/VoxNexusAI/VoxNexus-sherpa-mnn) `v0.1.0` and MIT-licensed [`Silero VAD`](https://github.com/snakers4/silero-vad).**

- **TestFlight Public Beta *(Recommended 1-Tap iPhone/iPad Install)***: <https://testflight.apple.com/join/jUEGs7RE>
- **Xcode Project**: `ios/VoxNexusOpenASR.xcodeproj` (Scheme: `VoxNexusOpenASR`)
- **Deployment Target**: `iOS 16.0+` (`iphoneos` `arm64` & `iphonesimulator` universal `arm64` + `x86_64`, iPhone & iPad)
- **Chinese Model (`.zip` `29.51 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1>
- **English Model (`.zip` `24.50 MiB`)**: <https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1>
- **Commercial License Registration**: <https://voxnexus.ai/community-license/register>

---

## 1. Dual-Track iOS Distribution Strategy

`VoxNexus OpenASR` (`ai.voxnexus.openasr`) is engineered for frictionless distribution across two complementary channels:

| Track | Channel & Artifact | Target Users & Installation Flow |
| --- | --- | --- |
| **Track A: Official TestFlight *(Recommended)*** | **[`Join TestFlight Public Beta`](https://testflight.apple.com/join/jUEGs7RE)**<br>(`ai.voxnexus.openasr` `v0.1.0 Build 3`) | General iOS / iPadOS users install in one tap via Apple TestFlight with zero Xcode or sideloading setup. Includes opaque 24-bit RGB `1024x1024` `AppIcon`, `PrivacyInfo.xcprivacy`, and `ITSAppUsesNonExemptEncryption = false`. |
| **Track B: Open-Source Release** | **GitHub Releases**<br>`VoxNexus-OpenASR-v0.1.0-ios-unsigned.ipa` (`5.82 MiB`, `SHA-256: 6555c3da47dbad73fb73da35e93cd147a1cda8ce0a399beca361e8fda1a7b0c7`) | Developers, QA labs, and power users:<br>- **TrollStore**: Installs directly via its clean ad-hoc Mach-O signature.<br>- **AltStore / SideStore / Sideloadly / Feather**: Re-signs cleanly with any free or paid personal Apple ID.<br>- **Xcode Source Build**: Build & deploy directly via `./scripts/fetch-prebuilt-sdk.sh`. |

---

## 1.5 Visual App Overview & Illustrated User Guide

### Step 1 — Unlocking Gated Models on Hugging Face & Commercial Registration

Neither this repository nor `VoxNexus-OpenASR-v0.1.0-ios-unsigned.ipa` bundles ASR model weights. Tap **`Models`** in the top bar of **`VoxNexus OpenASR`** to open the built-in **Model Manager**:

1. **Free Evaluation vs. Commercial Registration**: Evaluation, academic research, and non-commercial use are free under the **VoxNexus ASR Community License 1.0**. Commercial deployments require instant registration at [`https://voxnexus.ai/community-license/register`](https://voxnexus.ai/community-license/register) (accessible in one tap via **`Commercial License Portal`**).
2. **Unlock Gated Repositories Once on Hugging Face**: Tap **`Open Hugging Face Repo`** (or visit [`voxnexusai/VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) and [`voxnexusai/VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) in Safari) and submit the one-time gated access form.
3. **Install Weights via Any of 4 Native iOS Channels**:
   - **Channel 1 — Single-File `.zip` Bundle *(Recommended — No Token Needed)***: Download `VoxNexus-ASR-zh-mnn.zip` (`29.51 MiB`) or `VoxNexus-ASR-en-mnn.zip` (`24.50 MiB`) in Safari, then tap **`Select VoxNexus-ASR-{zh,en}-mnn.zip ...`** (verified and extracted in pure C via `<zlib.h>` CRC-32).
   - **Channel 2 — Direct HTTPS Download with `HF_TOKEN`**: Paste a Read-scoped Hugging Face token (`hf_...`) and tap **`Download`** (includes clear HTTP `401`/`403` gated unlock guidance).
   - **Channel 3 — Unzipped Folder or Loose Files**: Tap **`Select Folder...`** or **`Select Loose Files...`** in the iOS Files picker to select `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, and `tokens.txt` (browser duplicate suffixes like `encoder (1).mnn` are normalized automatically).
   - **Channel 4 — iOS Files App / Finder Drop Folder**: Copy files into **`On My iPhone/VoxNexus OpenASR/models/{zh,en}`** and tap **`Scan Local Folder`**.

<div align="center">
  <img src="../docs/screenshots/ios_model_manager.png" alt="VoxNexus OpenASR iOS — Model Manager & Commercial License Sheet" width="340">
  <p><em>VoxNexus OpenASR for iOS — Model Manager sheet displaying Gated Access &amp; Commercial Registration links alongside all 4 local and Hugging Face import channels.</em></p>
</div>

### Step 2 — Running Live Streaming (`60 ms`) & Offline Speech Recognition

Once **`Ready · ZH 28M`** or **`Ready · EN 24M`** illuminates in green, choose **`Stream (60ms)`** or **`Offline File`**, pick **`1T` / `2T` / `4T`** CPU threads, and tap **`Start Live Mic`**, **`Sample (4.0s)`**, or **`Stream WAV...` / `Select WAV File...`**. The 4-metric hardware HUD tracks real-time execution on Apple Silicon:

- **`RTF` (Real-Time Factor)**: `compute_ms / audio_ms` (`< 1.0` indicates faster-than-real-time execution).
- **`FIRST TOKEN (TTFT)` / `DECODE LATENCY`**: Milliseconds until the first streaming token appears (`TTFT`), or total `Silero VAD` + segment decode time in offline mode.
- **`MEMORY (PHYS)`**: Exact Mach `task_info(TASK_VM_INFO)` `phys_footprint` in `MB`.
- **`CPU LOAD`**: Live process thread CPU utilization `%` sampled across Mach `task_threads`.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="../docs/screenshots/ios_zh_stream.png" alt="VoxNexus OpenASR iOS — Chinese 60 ms Streaming Recognition" width="320">
      <br>
      <strong>Chinese <code>60 ms</code> Streaming + 4-Metric HUD (<code>VoxNexus-ASR-zh-28M-v1</code>)</strong>
    </td>
    <td width="50%" align="center">
      <img src="../docs/screenshots/ios_en_stream.png" alt="VoxNexus OpenASR iOS — English 60 ms Streaming Recognition" width="320">
      <br>
      <strong>English <code>60 ms</code> Streaming + 4-Metric HUD (<code>VoxNexus-ASR-en-24M-v1</code>)</strong>
    </td>
  </tr>
</table>

---

## 2. Application Architecture

`ios/` is 100% self-contained and fetches only the iOS `VoxNexusSherpaMnn.xcframework` (`ios-arm64` + `ios-arm64_x86_64-simulator`), importing the C API directly into Swift via an injected Clang `module.modulemap`:

```mermaid
flowchart TD
    UI["SwiftUI Layer (VoxNexusOpenASRApp / ContentView / SheetsView / AppViewModel)"]
    REPO["ModelRepository.swift (Zero Bundled ASR Weights · 4 Import Channels + Companion LICENSE/NOTICE)"]
    AUDIO["AudioCaptureService.swift (AVAudioSession + AVAudioEngine 48/44.1 kHz -> 16 kHz Mono Converter)"]
    BRIDGE["SherpaMnnBridge.swift (Swift Actor Binding import VoxNexusSherpaMnn C API)"]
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
| `scripts/fetch-prebuilt-sdk.sh` | Verifies SHA-256 of `VoxNexus-sherpa-mnn-v0.1.0-ios-xcframework.tar.gz`, injects `Headers/module.modulemap`, and stages `third_party/VoxNexusSherpaMnn.xcframework`. |
| `scripts/build-unsigned-ipa.sh` | Builds `iphoneos` (`arm64` Release), verifies zero bundled ASR weights, applies clean ad-hoc signature, and packages `VoxNexus-OpenASR-v0.1.0-ios-unsigned.ipa` + `.sha256`. |
| `Config/Info.plist` | Declares `VoxNexus OpenASR`, `NSMicrophoneUsageDescription`, `UIFileSharingEnabled`, `LSSupportsOpeningDocumentsInPlace`, and `ITSAppUsesNonExemptEncryption = false`. |
| `Config/PrivacyInfo.xcprivacy` | Apple Privacy Manifest (`NSPrivacyTracking = false`, `C617.1` FileTimestamp, `E174.1` DiskSpace). |
| `VoxNexusOpenASR/Native/AppleSysHelpers.{h,c}` | Pure C Mach `task_info(TASK_VM_INFO)` physical memory reader, `task_threads` CPU sampler (with full Mach port/VM deallocation), and Zip-Slip-safe `<zlib.h>` Central Directory `.zip` extractor. |
| `VoxNexusOpenASR/Engine/ModelRepository.swift` | Manages 4 model acquisition channels (`.zip` import, `HF_TOKEN` HTTPS download with HTTP `401`/`403` gate guidance, folder/loose-file picker with duplicate suffix normalization, and iOS Files `Documents/models/{zh,en}` scan). |
| `VoxNexusOpenASR/Engine/AudioCaptureService.swift` | Configures `AVAudioSession` (`.playAndRecord` / `.measurement`) and converts hardware input audio in real time to `16 kHz` mono `Float32` `60 ms` (`960`-sample) frames. |
| `VoxNexusOpenASR/Engine/SherpaMnnBridge.swift` | Thread-safe Swift `actor` driving `SherpaMnnOnlineRecognizer` (`zipformer2`, `modified_beam_search`, `beam=4`, `blank_penalty=0.6` zh / `0.0` en) and `SherpaMnnVoiceActivityDetector` across live mic, `60 ms` WAV streaming, and VAD-segmented offline transcription. |
| `VoxNexusOpenASR/UI/{VoxNexusOpenASRApp,AppViewModel,ContentView,SheetsView}.swift` | Dark-slate high-contrast SwiftUI interface, 4-metric hardware HUD, Model Manager & Legal/Privacy sheets, plus `SIMCTL_CHILD_VN_*` headless E2E automation hooks. |

---

## 3. Step-by-Step Developer Setup & Build Guide

### Prerequisites
- **macOS**: macOS 14.0+ with **Xcode 15.0 or newer** (`iOS 16.0+` deployment target)
- **Command-Line Tools**: Ensure `xcode-select -p` points to `/Applications/Xcode.app/Contents/Developer` (or prefix commands with `export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer`)

### Step 1: Fetch & Stage the Prebuilt iOS XCFramework

```bash
cd ios
./scripts/fetch-prebuilt-sdk.sh
```

This downloads and verifies `VoxNexus-sherpa-mnn-v0.1.0-ios-xcframework.tar.gz` (`SHA-256: 81edcc719ffe1af4fdde7a8a74188b060c54b18e4489d51d3efdf0bf6e31c2bc`) and stages `ios/third_party/VoxNexusSherpaMnn.xcframework` (git-ignored).

### Step 2: Open in Xcode or Build via `xcodebuild`

- **Interactive Xcode Workflow**:
  ```bash
  open VoxNexusOpenASR.xcodeproj
  ```
  Select scheme **`VoxNexusOpenASR`**, pick any iPhone Simulator (no signing certificate required) or physical iPhone, and press **`Cmd + R`**.

- **CLI Simulator Build**:
  ```bash
  xcodebuild -project VoxNexusOpenASR.xcodeproj -scheme VoxNexusOpenASR -sdk iphonesimulator -configuration Release build
  ```

- **CLI Physical Device (`iphoneos` `arm64`) Compile & Link Check (No Certificate Needed)**:
  ```bash
  xcodebuild -project VoxNexusOpenASR.xcodeproj -scheme VoxNexusOpenASR -sdk iphoneos -configuration Release CODE_SIGNING_ALLOWED=NO build
  ```

### Step 3: Configure Signing Team for Physical iPhone Deployment
1. In Xcode, click the **`VoxNexusOpenASR`** project root -> **Signing & Capabilities**.
2. Check **Automatically manage signing**, choose your Apple **Team** (`Personal Team` or `Apple Developer Program`), and adjust **Bundle Identifier** if using a personal free account (e.g., `ai.voxnexus.openasr.dev`).
3. Connect your iPhone via USB/Wi-Fi and press **`Cmd + R`**.

### Step 4: Import Official `.mnn` Model Weights & Run ASR
Neither the repository nor the compiled `.ipa` bundles ASR weights. Inside **`VoxNexus OpenASR`**, tap **`Models`** to load `VoxNexus-ASR-zh-28M-v1` or `VoxNexus-ASR-en-24M-v1` via any of 4 channels:
1. **Import `.zip` Bundle *(Recommended — No Token Needed)***: Unlock gated access once at [`huggingface.co/voxnexusai`](https://huggingface.co/voxnexusai), download `VoxNexus-ASR-zh-mnn.zip` (`29.51 MiB`) or `VoxNexus-ASR-en-mnn.zip` (`24.50 MiB`) in Safari, and tap **`Select VoxNexus-ASR-{zh,en}-mnn.zip ...`**.
2. **Download with `HF_TOKEN`**: Paste a Read-scoped Hugging Face token (`hf_...`) and tap **`Download`**.
3. **Import Folder or Loose Files**: Pick an unzipped folder or multi-select `encoder.mnn`, `decoder.mnn`, `joiner.mnn`, and `tokens.txt` in the iOS Files picker.
4. **iOS Files App / Finder Drag-and-Drop**: Copy model files into **`On My iPhone -> VoxNexus OpenASR -> models -> zh`** (or `en`) and tap **`Scan Local Folder`**.

### Step 5: Package Unsigned `.ipa` (GitHub Release) or Archive for TestFlight / App Store
- **Track B — Build `VoxNexus-OpenASR-v0.1.0-ios-unsigned.ipa` (+ `.sha256`)**:
  ```bash
  ./scripts/build-unsigned-ipa.sh
  ```
  Outputs `ios/build/release/VoxNexus-OpenASR-v0.1.0-ios-unsigned.ipa` (installable via TrollStore, AltStore, SideStore, or Sideloadly).
- **Track A — Archive for App Store Connect / TestFlight**:
  ```bash
  xcodebuild -project VoxNexusOpenASR.xcodeproj -scheme VoxNexusOpenASR -sdk iphoneos -configuration Release -archivePath build/VoxNexusOpenASR.xcarchive DEVELOPMENT_TEAM=<YOUR_TEAM_ID> CODE_SIGN_STYLE=Automatic CODE_SIGN_IDENTITY="Apple Distribution" archive
  ```

---

## 4. Measured iOS Verification & Benchmark Results

> **Platform Distinction**: The table below separates end-to-end `VoxNexus OpenASR` UI/C-API verification on `iPhone 17 Pro` Simulator (`iOS 26.5 arm64` on Apple Silicon host, `4.00 s` `16 kHz` speech samples with `Silero VAD` active) from isolated physical `iPhone 16 Pro` (`Apple A18 Pro 3nm`) engine benchmarks on the 100-utterance `AISHELL` test set.

### 4.1 End-to-End `VoxNexus OpenASR` Simulator Verification (`iPhone 17 Pro`, iOS 26.5 `arm64`, `2T`)

| Test Case (`4.00 s` `16 kHz` WAV) | Model Bundle | Cold Load | First-Token (`TTFT`) | Total Compute | Measured `RTF` | Mach `phys_footprint` | Status |
| --- | --- | :---: | :---: | :---: | :---: | :---: | :---: |
| **`zh-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-zh-28M-v1` | `199.4 ms` | `58.6 ms` | `268.6 ms` | **`0.0671`** (`0.0439` warm) | `58.0 - 91.5 MB` | **PASS** |
| **`zh-offline` (VAD + 1-shot decode)** | `VoxNexus-ASR-zh-28M-v1` | *(shared)* | — | `183.5 ms` | **`0.0459`** | `96.9 MB` | **PASS** |
| **`en-stream` (`60 ms` chunks + VAD)** | `VoxNexus-ASR-en-24M-v1` | `134.5 ms` | `38.1 ms` | `164.2 ms` | **`0.0410`** | `51.8 MB` | **PASS** |
| **`en-offline` (VAD + 1-shot decode)** | `VoxNexus-ASR-en-24M-v1` | *(shared)* | — | `114.6 ms` | **`0.0286`** | `52.4 MB` | **PASS** |

- **Physical Device Build Verification (`iphoneos` `arm64`)**: `VoxNexus-OpenASR-v0.1.0-ios-unsigned.ipa` (`5.82 MiB`, `arm64` Mach-O, `SHA-256: 6555c3da47dbad73fb73da35e93cd147a1cda8ce0a399beca361e8fda1a7b0c7`, `0` bundled ASR `.mnn` weights) compiled and linked with zero warnings.
- **Physical iPhone Reference (`iPhone 16 Pro`, `Apple A18 Pro 3nm`, iOS 26.5 `arm64`, `2T`, `AISHELL-100`)**: `VoxNexus-sherpa-mnn` achieves **`0.0126`** streaming `RTF` (`11.1 ms` `P50` active chunk), **`0.0131`** offline `RTF`, **`49.9 ms`** cold load, and **`82.3 MiB`** peak `phys_footprint` (for official multi-scenario `Open VN` accuracy, see the [`VoxNexus-ASR-zh-28M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1) and [`VoxNexus-ASR-en-24M-v1`](https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1) model cards).
