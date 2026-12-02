# Privacy Policy (`VoxNexus-ASR-Demo` — `android/`)

**Effective Date**: 2026-12-02  
**Application Package ID**: `ai.voxnexus.asr.demo`  
**Repository**: `https://github.com/VoxNexusAI/VoxNexus-ASR-Demo` (`android/`)

---

## 1. Core Guarantee: 100% On-Device Inference & Zero Cloud Upload

The `VoxNexus ASR` Android client processes all speech audio and transcriptions strictly locally on your Android device using `VoxNexus-sherpa-mnn` and MIT-licensed `Silero VAD`:

- **Zero Audio Upload**: Live microphone audio (`AudioRecord`) and user-selected `.wav` files never leave your device and are never transmitted over the Internet.
- **Zero Transcript Upload**: Recognized text remains strictly on your local screen and is never uploaded, logged, or shared with VoxNexus or any third party.
- **Zero Telemetry / Analytics SDKs**: This APK contains **zero** analytics, crash-reporting, advertising, or user-tracking libraries.

---

## 2. Android Permissions Scope

| Permission | Purpose | Network / Cloud Access? |
| --- | --- | --- |
| `android.permission.RECORD_AUDIO` | Used strictly when the user explicitly taps **"Start Live Mic"** to capture 16 kHz mono speech for local recognition; `AudioRecord` is released immediately upon stopping. | **No (100% Local)** |
| `android.permission.INTERNET` | Used **only when the user explicitly taps "2. In-App Download with HF Token"** to connect directly over HTTPS to `https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1` or `https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1` and fetch gated model files with `LICENSE` and `NOTICE`. Once imported offline via `.zip` or local directory, the app operates 100% in Airplane Mode. | **Model Download Only** |
| `android.permission.WAKE_LOCK` | Keeps the screen awake during active foreground live transcription so screen sleep does not interrupt audio capture. | **No** |

---

## 3. Local Storage & Data Deletion

- Downloaded or imported model files are stored in the app-specific directory `Android/data/ai.voxnexus.asr.demo/files/models/{zh,en}/`.
- Any user-entered read-only Hugging Face token is stored exclusively in private app `SharedPreferences` for model download authentication and is never sent to any domain other than `huggingface.co`.
- Clearing app storage or uninstalling the application in Android Settings permanently removes all local model files and preferences.

## 4. Contact

For privacy or security inquiries, please contact: `opensource@voxnexus.ai`.
