// Copyright 2026 VoxNexus
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <jni.h>
#include <android/log.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "sherpa-mnn/c-api/c-api.h"

#define LOG_TAG "VoxNexusASR_JNI"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

static double NowMs() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) * 1000.0 +
           static_cast<double>(ts.tv_nsec) * 1e-6;
}

static std::string JStringToStd(JNIEnv *env, jstring jstr) {
    if (!jstr) return "";
    const char *utf = env->GetStringUTFChars(jstr, nullptr);
    if (!utf) return "";
    std::string out(utf);
    env->ReleaseStringUTFChars(jstr, utf);
    return out;
}

static std::string TrimText(const char *raw) {
    if (!raw) return "";
    std::string s(raw);
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) {
        ++b;
    }
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) {
        --e;
    }
    return s.substr(b, e - b);
}

// Auto-selects official model-card blank_penalty (0.6 for Chinese CJK vocab, 0.0 for English BPE)
static float InferDefaultBlankPenalty(const std::string &tokens_path) {
    FILE *fp = fopen(tokens_path.c_str(), "rb");
    if (!fp) return 0.0f;
    uint8_t buf[8192];
    int cjk_count = 0;
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        for (size_t i = 0; i + 2 < n; ++i) {
            if (buf[i] >= 0xE4 && buf[i] <= 0xE9 &&
                (buf[i + 1] & 0xC0) == 0x80 &&
                (buf[i + 2] & 0xC0) == 0x80) {
                if (++cjk_count >= 16) {
                    fclose(fp);
                    return 0.6f;
                }
                i += 2;
            }
        }
    }
    fclose(fp);
    return 0.0f;
}

static bool ReadWavMono16k(const std::string &path, std::vector<float> *out_samples, int *out_orig_sr) {
    FILE *fp = fopen(path.c_str(), "rb");
    if (!fp) return false;

    uint8_t riff[12];
    if (fread(riff, 1, 12, fp) != 12 ||
        memcmp(riff, "RIFF", 4) != 0 ||
        memcmp(riff + 8, "WAVE", 4) != 0) {
        fclose(fp);
        return false;
    }

    uint16_t audio_fmt = 0;
    uint16_t channels = 0;
    uint32_t sample_rate = 0;
    uint16_t bits_per_sample = 0;
    std::vector<float> mono;

    while (!feof(fp)) {
        char chunk_id[4];
        uint32_t chunk_sz = 0;
        if (fread(chunk_id, 1, 4, fp) != 4) break;
        if (fread(&chunk_sz, 4, 1, fp) != 1) break;

        if (memcmp(chunk_id, "fmt ", 4) == 0) {
            uint8_t fmt_buf[16];
            if (chunk_sz < 16 || fread(fmt_buf, 1, 16, fp) != 16) {
                fclose(fp);
                return false;
            }
            memcpy(&audio_fmt, fmt_buf + 0, 2);
            memcpy(&channels, fmt_buf + 2, 2);
            memcpy(&sample_rate, fmt_buf + 4, 4);
            memcpy(&bits_per_sample, fmt_buf + 14, 2);
            if (chunk_sz > 16) {
                fseek(fp, static_cast<long>(chunk_sz - 16), SEEK_CUR);
            }
        } else if (memcmp(chunk_id, "data", 4) == 0) {
            if (channels == 0 || sample_rate == 0) {
                fclose(fp);
                return false;
            }
            if (audio_fmt == 1 && bits_per_sample == 16) {
                size_t total_i16 = chunk_sz / sizeof(int16_t);
                size_t frames = total_i16 / channels;
                std::vector<int16_t> raw(total_i16);
                size_t got = fread(raw.data(), sizeof(int16_t), total_i16, fp);
                frames = got / channels;
                mono.resize(frames);
                const float inv = 1.0f / 32768.0f;
                if (channels == 1) {
                    for (size_t i = 0; i < frames; ++i) {
                        mono[i] = static_cast<float>(raw[i]) * inv;
                    }
                } else {
                    for (size_t i = 0; i < frames; ++i) {
                        float acc = 0.0f;
                        for (uint16_t c = 0; c < channels; ++c) {
                            acc += static_cast<float>(raw[i * channels + c]) * inv;
                        }
                        mono[i] = acc / static_cast<float>(channels);
                    }
                }
            } else if (audio_fmt == 3 && bits_per_sample == 32) {
                size_t total_f32 = chunk_sz / sizeof(float);
                size_t frames = total_f32 / channels;
                std::vector<float> raw(total_f32);
                size_t got = fread(raw.data(), sizeof(float), total_f32, fp);
                frames = got / channels;
                mono.resize(frames);
                for (size_t i = 0; i < frames; ++i) {
                    float acc = 0.0f;
                    for (uint16_t c = 0; c < channels; ++c) {
                        acc += raw[i * channels + c];
                    }
                    mono[i] = std::max(-1.0f, std::min(1.0f, acc / static_cast<float>(channels)));
                }
            } else {
                fclose(fp);
                return false;
            }
            break;
        } else {
            fseek(fp, static_cast<long>(chunk_sz), SEEK_CUR);
        }
        if (chunk_sz & 1u) {
            fseek(fp, 1L, SEEK_CUR);
        }
    }
    fclose(fp);

    if (mono.empty() || sample_rate == 0) return false;
    if (out_orig_sr) *out_orig_sr = static_cast<int>(sample_rate);

    if (sample_rate == 16000) {
        *out_samples = std::move(mono);
    } else {
        double ratio = static_cast<double>(sample_rate) / 16000.0;
        size_t out_len = static_cast<size_t>(static_cast<double>(mono.size()) / ratio);
        out_samples->resize(out_len);
        for (size_t i = 0; i < out_len; ++i) {
            double src_pos = static_cast<double>(i) * ratio;
            size_t idx = static_cast<size_t>(src_pos);
            size_t next = std::min(idx + 1, mono.size() - 1);
            float frac = static_cast<float>(src_pos - static_cast<double>(idx));
            (*out_samples)[i] = mono[idx] * (1.0f - frac) + mono[next] * frac;
        }
    }
    return !out_samples->empty();
}

struct VoxNexusAsrContext {
    std::mutex mu;
    std::string model_dir;
    std::string vad_path;
    int num_threads = 2;
    double cold_load_ms = 0.0;

    const SherpaMnnOnlineRecognizer *online_rec = nullptr;
    const SherpaMnnOfflineRecognizer *offline_rec = nullptr;
    const SherpaMnnVoiceActivityDetector *stream_vad = nullptr;
    const SherpaMnnOnlineStream *live_stream = nullptr;

    // Live streaming session state
    std::string finalized_text;
    std::string partial_text;
    double stream_compute_ms = 0.0;
    double stream_audio_ms = 0.0;
    double first_token_latency_ms = -1.0;
    double speech_onset_wall_ms = -1.0;
    bool got_first_token = false;
    int endpoint_count = 0;

    ~VoxNexusAsrContext() {
        if (live_stream) {
            SherpaMnnDestroyOnlineStream(live_stream);
            live_stream = nullptr;
        }
        if (stream_vad) {
            SherpaMnnDestroyVoiceActivityDetector(stream_vad);
            stream_vad = nullptr;
        }
        if (online_rec) {
            SherpaMnnDestroyOnlineRecognizer(online_rec);
            online_rec = nullptr;
        }
        if (offline_rec) {
            SherpaMnnDestroyOfflineRecognizer(offline_rec);
            offline_rec = nullptr;
        }
    }

    const SherpaMnnVoiceActivityDetector *CreateVadInstance() const {
        if (vad_path.empty()) return nullptr;
        SherpaMnnVadModelConfig vad_cfg;
        memset(&vad_cfg, 0, sizeof(vad_cfg));
        vad_cfg.silero_vad.model = vad_path.c_str();
        vad_cfg.silero_vad.threshold = 0.50f;
        vad_cfg.silero_vad.min_silence_duration = 0.35f;
        vad_cfg.silero_vad.min_speech_duration = 0.20f;
        vad_cfg.silero_vad.window_size = 512;
        vad_cfg.silero_vad.max_speech_duration = 20.0f;
        vad_cfg.sample_rate = 16000;
        vad_cfg.num_threads = 1;
        vad_cfg.provider = "cpu";
        vad_cfg.debug = 0;
        return SherpaMnnCreateVoiceActivityDetector(&vad_cfg, 60.0f);
    }

    std::string DecodeWholeSegmentLocked(const float *samples, int32_t n) {
        if (n <= 0 || !samples) return "";
        if (online_rec) {
            const SherpaMnnOnlineStream *s = SherpaMnnCreateOnlineStream(online_rec);
            if (!s) return "";
            SherpaMnnOnlineStreamAcceptWaveform(s, 16000, samples, n);
            std::vector<float> tail_zeros(24000, 0.0f);  // 1.5s tail flush matching official C48 model card
            SherpaMnnOnlineStreamAcceptWaveform(s, 16000, tail_zeros.data(), static_cast<int32_t>(tail_zeros.size()));
            SherpaMnnOnlineStreamInputFinished(s);
            while (SherpaMnnIsOnlineStreamReady(online_rec, s)) {
                SherpaMnnDecodeOnlineStream(online_rec, s);
            }
            const SherpaMnnOnlineRecognizerResult *res = SherpaMnnGetOnlineStreamResult(online_rec, s);
            std::string txt = res ? TrimText(res->text) : "";
            if (res) SherpaMnnDestroyOnlineRecognizerResult(res);
            SherpaMnnDestroyOnlineStream(s);
            return txt;
        }
        if (offline_rec) {
            const SherpaMnnOfflineStream *s = SherpaMnnCreateOfflineStream(offline_rec);
            if (!s) return "";
            SherpaMnnAcceptWaveformOffline(s, 16000, samples, n);
            SherpaMnnDecodeOfflineStream(offline_rec, s);
            const SherpaMnnOfflineRecognizerResult *res = SherpaMnnGetOfflineStreamResult(s);
            std::string txt = res ? TrimText(res->text) : "";
            if (res) SherpaMnnDestroyOfflineRecognizerResult(res);
            SherpaMnnDestroyOfflineStream(s);
            return txt;
        }
        return "";
    }

    std::string BuildCombinedTranscript() const {
        if (finalized_text.empty()) return partial_text;
        if (partial_text.empty()) return finalized_text;
        return finalized_text + " " + partial_text;
    }

    void AppendFinalizedUtterance(const std::string &utt) {
        if (utt.empty()) return;
        if (!finalized_text.empty()) {
            finalized_text += " ";
        }
        finalized_text += utt;
    }
};

static VoxNexusAsrContext *FromHandle(jlong handle) {
    if (handle == 0) return nullptr;
    return reinterpret_cast<VoxNexusAsrContext *>(static_cast<uintptr_t>(handle));
}

}  // namespace

extern "C" JNIEXPORT jlong JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeCreateEngine(
        JNIEnv *env,
        jclass /*cls*/,
        jstring jModelDir,
        jstring jVadModelPath,
        jint numThreads) {
    std::string model_dir = JStringToStd(env, jModelDir);
    std::string vad_path = JStringToStd(env, jVadModelPath);
    int threads = std::max(1, std::min(static_cast<int>(numThreads), 8));

    std::string enc = model_dir + "/encoder.mnn";
    std::string dec = model_dir + "/decoder.mnn";
    std::string joi = model_dir + "/joiner.mnn";
    std::string tok = model_dir + "/tokens.txt";

    auto *ctx = new VoxNexusAsrContext();
    ctx->model_dir = model_dir;
    ctx->vad_path = vad_path;
    ctx->num_threads = threads;

    double t0 = NowMs();

    const float blank_penalty = InferDefaultBlankPenalty(tok);

    SherpaMnnOnlineRecognizerConfig online_cfg;
    memset(&online_cfg, 0, sizeof(online_cfg));
    online_cfg.feat_config.sample_rate = 16000;
    online_cfg.feat_config.feature_dim = 80;
    online_cfg.model_config.transducer.encoder = enc.c_str();
    online_cfg.model_config.transducer.decoder = dec.c_str();
    online_cfg.model_config.transducer.joiner = joi.c_str();
    online_cfg.model_config.tokens = tok.c_str();
    online_cfg.model_config.num_threads = threads;
    online_cfg.model_config.provider = "cpu";
    online_cfg.model_config.debug = 0;
    online_cfg.decoding_method = "modified_beam_search";
    online_cfg.max_active_paths = 4;
    online_cfg.blank_penalty = blank_penalty;
    online_cfg.enable_endpoint = 1;
    online_cfg.rule1_min_trailing_silence = 2.0f;
    online_cfg.rule2_min_trailing_silence = 1.0f;
    online_cfg.rule3_min_utterance_length = 20.0f;

    ctx->online_rec = SherpaMnnCreateOnlineRecognizer(&online_cfg);
    if (!ctx->online_rec) {
        SherpaMnnOfflineRecognizerConfig off_cfg;
        memset(&off_cfg, 0, sizeof(off_cfg));
        off_cfg.feat_config.sample_rate = 16000;
        off_cfg.feat_config.feature_dim = 80;
        off_cfg.model_config.transducer.encoder = enc.c_str();
        off_cfg.model_config.transducer.decoder = dec.c_str();
        off_cfg.model_config.transducer.joiner = joi.c_str();
        off_cfg.model_config.tokens = tok.c_str();
        off_cfg.model_config.num_threads = threads;
        off_cfg.model_config.provider = "cpu";
        off_cfg.model_config.debug = 0;
        off_cfg.decoding_method = "modified_beam_search";
        off_cfg.max_active_paths = 4;
        off_cfg.blank_penalty = blank_penalty;
        ctx->offline_rec = SherpaMnnCreateOfflineRecognizer(&off_cfg);
    }

    ctx->cold_load_ms = NowMs() - t0;

    if (!ctx->online_rec && !ctx->offline_rec) {
        LOGE("Failed to load VoxNexus-sherpa-mnn model from %s", model_dir.c_str());
        delete ctx;
        return 0;
    }

    if (!vad_path.empty()) {
        ctx->stream_vad = ctx->CreateVadInstance();
        if (!ctx->stream_vad) {
            LOGE("Warning: Failed to initialize Silero VAD from %s", vad_path.c_str());
        }
    }

    LOGI("Loaded VoxNexus-sherpa-mnn engine in %.2f ms (threads=%d, vad=%s)",
         ctx->cold_load_ms, threads, ctx->stream_vad ? "enabled" : "disabled");
    return static_cast<jlong>(reinterpret_cast<uintptr_t>(ctx));
}

extern "C" JNIEXPORT jdouble JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeGetLastLoadMs(
        JNIEnv * /*env*/,
        jclass /*cls*/,
        jlong handle) {
    VoxNexusAsrContext *ctx = FromHandle(handle);
    if (!ctx) return 0.0;
    std::lock_guard<std::mutex> lock(ctx->mu);
    return ctx->cold_load_ms;
}

extern "C" JNIEXPORT void JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeDestroyEngine(
        JNIEnv * /*env*/,
        jclass /*cls*/,
        jlong handle) {
    VoxNexusAsrContext *ctx = FromHandle(handle);
    if (!ctx) return;
    delete ctx;
}

extern "C" JNIEXPORT void JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeStartStream(
        JNIEnv * /*env*/,
        jclass /*cls*/,
        jlong handle) {
    VoxNexusAsrContext *ctx = FromHandle(handle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->mu);
    if (ctx->live_stream) {
        SherpaMnnDestroyOnlineStream(ctx->live_stream);
        ctx->live_stream = nullptr;
    }
    if (ctx->online_rec) {
        ctx->live_stream = SherpaMnnCreateOnlineStream(ctx->online_rec);
    }
    if (ctx->stream_vad) {
        SherpaMnnVoiceActivityDetectorReset(ctx->stream_vad);
    }
    ctx->finalized_text.clear();
    ctx->partial_text.clear();
    ctx->stream_compute_ms = 0.0;
    ctx->stream_audio_ms = 0.0;
    ctx->first_token_latency_ms = -1.0;
    ctx->speech_onset_wall_ms = -1.0;
    ctx->got_first_token = false;
    ctx->endpoint_count = 0;
}

extern "C" JNIEXPORT jstring JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeAcceptStreamChunk(
        JNIEnv *env,
        jclass /*cls*/,
        jlong handle,
        jshortArray jPcm16,
        jint length,
        jdoubleArray jOutMetrics) {
    VoxNexusAsrContext *ctx = FromHandle(handle);
    if (!ctx || !jPcm16 || length <= 0) {
        return env->NewStringUTF("");
    }

    std::lock_guard<std::mutex> lock(ctx->mu);
    jsize arr_len = env->GetArrayLength(jPcm16);
    int n = std::min(static_cast<int>(length), static_cast<int>(arr_len));
    if (n <= 0) return env->NewStringUTF(ctx->BuildCombinedTranscript().c_str());

    std::vector<int16_t> pcm(n);
    env->GetShortArrayRegion(jPcm16, 0, n, reinterpret_cast<jshort *>(pcm.data()));

    std::vector<float> samples(n);
    const float inv = 1.0f / 32768.0f;
    for (int i = 0; i < n; ++i) {
        samples[i] = static_cast<float>(pcm[i]) * inv;
    }

    double t0 = NowMs();
    int vad_detected = 0;
    bool vad_endpoint_triggered = false;

    if (ctx->stream_vad) {
        SherpaMnnVoiceActivityDetectorAcceptWaveform(ctx->stream_vad, samples.data(), n);
        vad_detected = SherpaMnnVoiceActivityDetectorDetected(ctx->stream_vad);
        if (vad_detected && ctx->speech_onset_wall_ms < 0.0) {
            ctx->speech_onset_wall_ms = t0;
        }
        while (!SherpaMnnVoiceActivityDetectorEmpty(ctx->stream_vad)) {
            const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(ctx->stream_vad);
            if (seg) {
                SherpaMnnDestroySpeechSegment(seg);
            }
            SherpaMnnVoiceActivityDetectorPop(ctx->stream_vad);
            vad_endpoint_triggered = true;
        }
    } else if (ctx->speech_onset_wall_ms < 0.0) {
        ctx->speech_onset_wall_ms = t0;
    }

    if (ctx->online_rec && ctx->live_stream) {
        SherpaMnnOnlineStreamAcceptWaveform(ctx->live_stream, 16000, samples.data(), n);
        while (SherpaMnnIsOnlineStreamReady(ctx->online_rec, ctx->live_stream)) {
            SherpaMnnDecodeOnlineStream(ctx->online_rec, ctx->live_stream);
        }
        const SherpaMnnOnlineRecognizerResult *res =
                SherpaMnnGetOnlineStreamResult(ctx->online_rec, ctx->live_stream);
        std::string cur = res ? TrimText(res->text) : "";
        if (res) SherpaMnnDestroyOnlineRecognizerResult(res);

        if (!cur.empty() && !ctx->got_first_token) {
            ctx->got_first_token = true;
            double chunk_done = NowMs();
            // Pure engine first-token compute latency (plus step latency)
            ctx->first_token_latency_ms = ctx->stream_compute_ms + (chunk_done - t0);
        }
        ctx->partial_text = cur;

        bool rec_endpoint = SherpaMnnOnlineStreamIsEndpoint(ctx->online_rec, ctx->live_stream) != 0;
        if ((rec_endpoint || vad_endpoint_triggered) && !ctx->partial_text.empty()) {
            ctx->AppendFinalizedUtterance(ctx->partial_text);
            ctx->partial_text.clear();
            SherpaMnnOnlineStreamReset(ctx->online_rec, ctx->live_stream);
            ctx->endpoint_count += 1;
        }
    }

    double chunk_ms = NowMs() - t0;
    ctx->stream_compute_ms += chunk_ms;
    ctx->stream_audio_ms += static_cast<double>(n) * 1000.0 / 16000.0;
    double rtf = (ctx->stream_audio_ms > 0.0) ? (ctx->stream_compute_ms / ctx->stream_audio_ms) : 0.0;

    if (jOutMetrics && env->GetArrayLength(jOutMetrics) >= 6) {
        jdouble m[6];
        m[0] = rtf;
        m[1] = ctx->first_token_latency_ms;
        m[2] = ctx->stream_compute_ms;
        m[3] = ctx->stream_audio_ms;
        m[4] = vad_detected ? 1.0 : 0.0;
        m[5] = static_cast<double>(ctx->endpoint_count);
        env->SetDoubleArrayRegion(jOutMetrics, 0, 6, m);
    }

    std::string combined = ctx->BuildCombinedTranscript();
    return env->NewStringUTF(combined.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeFinishStream(
        JNIEnv *env,
        jclass /*cls*/,
        jlong handle,
        jdoubleArray jOutMetrics) {
    VoxNexusAsrContext *ctx = FromHandle(handle);
    if (!ctx) return env->NewStringUTF("");

    std::lock_guard<std::mutex> lock(ctx->mu);
    double t0 = NowMs();

    if (ctx->stream_vad) {
        SherpaMnnVoiceActivityDetectorFlush(ctx->stream_vad);
        while (!SherpaMnnVoiceActivityDetectorEmpty(ctx->stream_vad)) {
            const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(ctx->stream_vad);
            if (seg) SherpaMnnDestroySpeechSegment(seg);
            SherpaMnnVoiceActivityDetectorPop(ctx->stream_vad);
            ctx->endpoint_count += 1;
        }
    }

    if (ctx->online_rec && ctx->live_stream) {
        std::vector<float> tail_zeros(24000, 0.0f);  // 1.5s tail flush matching official C48 model card
        SherpaMnnOnlineStreamAcceptWaveform(
                ctx->live_stream, 16000, tail_zeros.data(), static_cast<int32_t>(tail_zeros.size()));
        SherpaMnnOnlineStreamInputFinished(ctx->live_stream);
        while (SherpaMnnIsOnlineStreamReady(ctx->online_rec, ctx->live_stream)) {
            SherpaMnnDecodeOnlineStream(ctx->online_rec, ctx->live_stream);
        }
        const SherpaMnnOnlineRecognizerResult *res =
                SherpaMnnGetOnlineStreamResult(ctx->online_rec, ctx->live_stream);
        std::string cur = res ? TrimText(res->text) : "";
        if (res) SherpaMnnDestroyOnlineRecognizerResult(res);

        if (!cur.empty()) {
            if (!ctx->got_first_token) {
                ctx->got_first_token = true;
                ctx->first_token_latency_ms = ctx->stream_compute_ms + (NowMs() - t0);
            }
            ctx->AppendFinalizedUtterance(cur);
            ctx->partial_text.clear();
        }
        SherpaMnnDestroyOnlineStream(ctx->live_stream);
        ctx->live_stream = nullptr;
    }

    ctx->stream_compute_ms += (NowMs() - t0);
    double rtf = (ctx->stream_audio_ms > 0.0) ? (ctx->stream_compute_ms / ctx->stream_audio_ms) : 0.0;

    if (jOutMetrics && env->GetArrayLength(jOutMetrics) >= 6) {
        jdouble m[6];
        m[0] = rtf;
        m[1] = (ctx->first_token_latency_ms >= 0.0) ? ctx->first_token_latency_ms : ctx->stream_compute_ms;
        m[2] = ctx->stream_compute_ms;
        m[3] = ctx->stream_audio_ms;
        m[4] = 0.0;
        m[5] = static_cast<double>(ctx->endpoint_count);
        env->SetDoubleArrayRegion(jOutMetrics, 0, 6, m);
    }

    std::string combined = ctx->BuildCombinedTranscript();
    return env->NewStringUTF(combined.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeTranscribeWaveFileOffline(
        JNIEnv *env,
        jclass /*cls*/,
        jlong handle,
        jstring jWavPath,
        jdoubleArray jOutMetrics) {
    VoxNexusAsrContext *ctx = FromHandle(handle);
    if (!ctx || !jWavPath) return env->NewStringUTF("");

    std::string wav_path = JStringToStd(env, jWavPath);
    std::vector<float> audio_16k;
    int orig_sr = 16000;
    if (!ReadWavMono16k(wav_path, &audio_16k, &orig_sr)) {
        LOGE("Failed to parse WAV file: %s", wav_path.c_str());
        return env->NewStringUTF("");
    }

    std::lock_guard<std::mutex> lock(ctx->mu);
    double audio_ms = static_cast<double>(audio_16k.size()) * 1000.0 / 16000.0;
    double t0 = NowMs();

    struct SegBuf {
        int32_t start_sample;
        std::vector<float> pcm;
    };
    std::vector<SegBuf> segments;

    const SherpaMnnVoiceActivityDetector *vad = ctx->CreateVadInstance();
    if (vad) {
        const size_t win = 512;
        size_t pos = 0;
        while (pos < audio_16k.size()) {
            size_t chunk = std::min(win, audio_16k.size() - pos);
            SherpaMnnVoiceActivityDetectorAcceptWaveform(vad, audio_16k.data() + pos, static_cast<int32_t>(chunk));
            pos += chunk;
            while (!SherpaMnnVoiceActivityDetectorEmpty(vad)) {
                const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(vad);
                if (seg && seg->n > 0 && seg->samples) {
                    SegBuf sb;
                    sb.start_sample = seg->start;
                    sb.pcm.assign(seg->samples, seg->samples + seg->n);
                    segments.push_back(std::move(sb));
                }
                if (seg) SherpaMnnDestroySpeechSegment(seg);
                SherpaMnnVoiceActivityDetectorPop(vad);
            }
        }
        SherpaMnnVoiceActivityDetectorFlush(vad);
        while (!SherpaMnnVoiceActivityDetectorEmpty(vad)) {
            const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(vad);
            if (seg && seg->n > 0 && seg->samples) {
                SegBuf sb;
                sb.start_sample = seg->start;
                sb.pcm.assign(seg->samples, seg->samples + seg->n);
                segments.push_back(std::move(sb));
            }
            if (seg) SherpaMnnDestroySpeechSegment(seg);
            SherpaMnnVoiceActivityDetectorPop(vad);
        }
        SherpaMnnDestroyVoiceActivityDetector(vad);
    }

    int vad_seg_count = static_cast<int>(segments.size());
    if (segments.empty()) {
        SegBuf full;
        full.start_sample = 0;
        full.pcm = audio_16k;
        segments.push_back(std::move(full));
    }

    double speech_samples = 0.0;
    std::ostringstream joined_text;
    for (size_t i = 0; i < segments.size(); ++i) {
        speech_samples += static_cast<double>(segments[i].pcm.size());
        std::string txt = ctx->DecodeWholeSegmentLocked(
                segments[i].pcm.data(), static_cast<int32_t>(segments[i].pcm.size()));
        if (!txt.empty()) {
            if (joined_text.tellp() > 0) joined_text << " ";
            joined_text << txt;
        }
    }

    double compute_ms = NowMs() - t0;
    double rtf = (audio_ms > 0.0) ? (compute_ms / audio_ms) : 0.0;
    double speech_ms = speech_samples * 1000.0 / 16000.0;

    if (jOutMetrics && env->GetArrayLength(jOutMetrics) >= 5) {
        jdouble m[5];
        m[0] = rtf;
        m[1] = compute_ms;
        m[2] = audio_ms;
        m[3] = static_cast<double>(vad_seg_count);
        m[4] = speech_ms;
        env->SetDoubleArrayRegion(jOutMetrics, 0, 5, m);
    }

    std::string final_str = joined_text.str();
    return env->NewStringUTF(final_str.c_str());
}
