# Privacy Policy (`VoxNexus-ASR-Demo`)

**Effective Date**: 2026-12-02  
**Application Identifiers**: `ai.voxnexus.openasr` (`VoxNexus OpenASR` for iOS & macOS), `ai.voxnexus.asr.demo` (`VoxNexus ASR` for Android), `VoxNexusOpenASR.exe` (Windows), `voxnexus-openasr` (Linux), and `VoxNexus OpenASR Self-Hosted Web Studio` (`web/`)  
**Repository**: `https://github.com/VoxNexusAI/VoxNexus-ASR-Demo`

---

## 1. Core Guarantee: 100% On-Device / Self-Hosted Inference & Zero Cloud Upload

All six reference applications in `VoxNexus-ASR-Demo` (`android/`, `ios/`, `macos/`, `windows/`, `linux/`, and self-hosted `web/`) execute voice activity detection and speech-to-text decoding strictly locally using `VoxNexus-sherpa-mnn` and MIT-licensed `Silero VAD`:

- **Zero Audio Upload**: Live microphone audio and user-selected `.wav` files are processed exclusively in local memory (or inside your own self-hosted server/container when running `web/`) and are **never transmitted** to VoxNexus or any external cloud API.
- **Zero Transcript Upload**: Recognized partial and final transcripts remain strictly local and are **never uploaded, logged, or shared** with VoxNexus or any third party.
- **Zero Telemetry / Analytics SDKs**: None of the client applications include analytics, crash-reporting, advertising, fingerprinting, or user-tracking SDKs (`NSPrivacyTracking = false` in Apple `PrivacyInfo.xcprivacy`).

---

## 2. Platform Permissions & OS API Scope

| Platform | Permission / Capability | Purpose | External Network Access? |
| --- | --- | --- | --- |
| **iOS (`VoxNexus OpenASR`)** | `NSMicrophoneUsageDescription` | Captures live audio via `AVAudioEngine` strictly while **"Start Live Mic"** is active; resampled in memory to `16 kHz` mono PCM. | **No (100% Local)** |
| **macOS (`VoxNexus OpenASR`)** | `NSMicrophoneUsageDescription` | Captures live audio via `AVAudioEngine` strictly while **"Start Live Mic"** is active; resampled in memory to `16 kHz` mono PCM. | **No (100% Local)** |
| **iOS & macOS** | `PrivacyInfo.xcprivacy` (`C617.1`, `E174.1`) | Declares standard local file timestamp and disk space checks used solely to inspect imported model files in the app container. | **No** |
| **Android (`VoxNexus ASR`)** | `android.permission.RECORD_AUDIO` & `WAKE_LOCK` | Captures `16 kHz` mono PCM speech strictly while **"Start Live Mic"** is active and keeps foreground transcription awake. | **No (100% Local)** |
| **Windows (`VoxNexusOpenASR.exe`)** | `WinMM` (`waveInOpen`) | Captures `16 kHz` 16-bit mono PCM audio strictly while **"Start Live Mic"** is active. | **No (100% Local)** |
| **Linux (`voxnexus-openasr`)** | PulseAudio (`parec`) / ALSA (`arecord`) | Streams `16 kHz` mono PCM audio strictly while **"Start Live Mic"** is active. | **No (100% Local)** |
| **All Clients (`HF_TOKEN` Optional)** | Outbound HTTPS (`huggingface.co`) | Triggered **only** when the user explicitly clicks **"Download with HF_TOKEN"** to pull gated `.zip` weights from `https://huggingface.co/voxnexusai`. | **Explicit Model Download Only** |

Once model weights are imported offline via `.zip` archive, local folder picker, or mounted volume, every client operates **100% offline in Airplane Mode or air-gapped intranets**.

---

## 3. Local Storage & Data Deletion

- **iOS (`ai.voxnexus.openasr`)**: Imported models are stored inside the app's sandboxed container (`Application Support/VoxNexusOpenASR/models/{zh,en}/` or `Documents/models/{zh,en}/`). Deleting the app removes the entire container permanently.
- **macOS (`ai.voxnexus.openasr`)**: Imported models are stored under `~/Library/Application Support/VoxNexusOpenASR/models/{zh,en}/` (or scanned from `~/Documents/VoxNexusOpenASR/models/{zh,en}/`).
- **Android (`ai.voxnexus.asr.demo`)**: Imported models are stored under `Android/data/ai.voxnexus.asr.demo/files/models/{zh,en}/`. Clearing app storage or uninstalling the APK removes all local models and preferences.
- **Windows (`VoxNexusOpenASR.exe`)**: Imported models are stored under `%LOCALAPPDATA%\VoxNexusOpenASR\models\{zh,en}\`. Deleting that folder and the extracted app folder leaves zero registry or system residue.
- **Linux (`voxnexus-openasr`)**: Imported models are stored under `~/.local/share/voxnexus-openasr/models/{zh,en}/` (`$XDG_DATA_HOME`).
- **Self-Hosted Web (`web/`)**: Uploaded audio waveforms are decoded transiently in memory (`soundfile` / `numpy`) and discarded immediately after transcription; imported models reside under `web/models/{zh,en}/` or your configured `VOXNEXUS_MODELS_DIR`.

## 4. Contact

For privacy or security inquiries, please contact: `opensource@voxnexus.ai`.
