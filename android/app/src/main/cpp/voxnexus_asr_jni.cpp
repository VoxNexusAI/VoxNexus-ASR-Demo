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
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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

static constexpr int kSysCpuIsolated = 0;
static constexpr int kSysCpuProcStat = 1;
static constexpr int kSysCpuCpuFreq = 2;

static uint64_t MonotonicNs() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL +
           static_cast<uint64_t>(ts.tv_nsec);
}

static uint64_t ProcessCpuTimeNs() {
    struct timespec ts {};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) {
        return 0ULL;
    }
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL +
           static_cast<uint64_t>(ts.tv_nsec);
}

static double NowMs() {
    return static_cast<double>(MonotonicNs()) * 1e-6;
}

static int GetLogicalCores() {
    long n = sysconf(_SC_NPROCESSORS_CONF);
    if (n <= 0) {
        n = sysconf(_SC_NPROCESSORS_ONLN);
    }
    return (n > 0) ? static_cast<int>(n) : 1;
}

static double ReadProcessRssMbFast() {
    static long s_page_size = 0;
    if (s_page_size <= 0) {
        long ps = sysconf(_SC_PAGESIZE);
        s_page_size = (ps > 0) ? ps : 4096L;
    }
    FILE *fp = fopen("/proc/self/statm", "rb");
    if (fp) {
        char buf[128];
        size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
        fclose(fp);
        if (n > 0) {
            buf[n] = '\0';
            unsigned long long total_pages = 0ULL;
            unsigned long long resident_pages = 0ULL;
            if (sscanf(buf, "%llu %llu", &total_pages, &resident_pages) == 2 && resident_pages > 0ULL) {
                return (static_cast<double>(resident_pages) * static_cast<double>(s_page_size)) /
                       (1024.0 * 1024.0);
            }
        }
    }

    FILE *sfp = fopen("/proc/self/status", "rb");
    if (sfp) {
        char line[256];
        while (fgets(line, sizeof(line), sfp)) {
            if (strncmp(line, "VmRSS:", 6) == 0) {
                unsigned long long kb = 0ULL;
                if (sscanf(line + 6, "%llu", &kb) == 1) {
                    fclose(sfp);
                    return static_cast<double>(kb) / 1024.0;
                }
                break;
            }
        }
        fclose(sfp);
    }
    return 0.0;
}

static bool ReadSmallLongFromFile(const char *path, int64_t *out_val) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    char buf[64];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    if (n == 0) return false;
    buf[n] = '\0';
    char *end_ptr = nullptr;
    long long v = strtoll(buf, &end_ptr, 10);
    if (end_ptr == buf) return false;
    *out_val = static_cast<int64_t>(v);
    return true;
}

static bool ReadProcStatCpuTicks(uint64_t *out_busy, uint64_t *out_total) {
    FILE *fp = fopen("/proc/stat", "rb");
    if (!fp) return false;
    char line[512];
    bool ok = false;
    if (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "cpu ", 4) == 0) {
            unsigned long long user = 0, nice = 0, sys = 0, idle = 0;
            unsigned long long iowait = 0, irq = 0, softirq = 0, steal = 0;
            int fields = sscanf(line + 4, "%llu %llu %llu %llu %llu %llu %llu %llu",
                                &user, &nice, &sys, &idle, &iowait, &irq, &softirq, &steal);
            if (fields >= 4) {
                uint64_t busy = user + nice + sys + irq + softirq + steal;
                uint64_t total = busy + idle + iowait;
                if (total > 0ULL) {
                    *out_busy = busy;
                    *out_total = total;
                    ok = true;
                }
            }
        }
    }
    fclose(fp);
    return ok;
}

static bool ReadCpuFreqWeightedPercent(double *out_pct) {
    static std::mutex s_freq_mu;
    static std::vector<int64_t> s_cached_max_khz;

    const int n_cores = GetLogicalCores();
    std::lock_guard<std::mutex> lock(s_freq_mu);
    if (static_cast<int>(s_cached_max_khz.size()) != n_cores) {
        s_cached_max_khz.assign(n_cores, 0);
        for (int i = 0; i < n_cores; ++i) {
            char max_path[128];
            snprintf(max_path, sizeof(max_path),
                     "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
            int64_t max_khz = 0;
            if (!ReadSmallLongFromFile(max_path, &max_khz) || max_khz <= 0) {
                snprintf(max_path, sizeof(max_path),
                         "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_max_freq", i);
                ReadSmallLongFromFile(max_path, &max_khz);
            }
            if (max_khz > 0) {
                s_cached_max_khz[i] = max_khz;
            }
        }
    }

    int readable_cores = 0;
    double sum_cur_khz = 0.0;
    double sum_max_khz = 0.0;
    for (int i = 0; i < n_cores; ++i) {
        int64_t max_khz = s_cached_max_khz[i];
        if (max_khz <= 0) continue;

        char online_path[128];
        snprintf(online_path, sizeof(online_path),
                 "/sys/devices/system/cpu/cpu%d/online", i);
        int64_t online_flag = 1;
        if (ReadSmallLongFromFile(online_path, &online_flag) && online_flag == 0) {
            readable_cores++;
            sum_max_khz += static_cast<double>(max_khz);
            continue;
        }

        char cur_path[128];
        snprintf(cur_path, sizeof(cur_path),
                 "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", i);
        int64_t cur_khz = 0;
        if (!ReadSmallLongFromFile(cur_path, &cur_khz) || cur_khz < 0) {
            snprintf(cur_path, sizeof(cur_path),
                     "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_cur_freq", i);
            if (!ReadSmallLongFromFile(cur_path, &cur_khz) || cur_khz < 0) {
                continue;
            }
        }
        readable_cores++;
        sum_cur_khz += static_cast<double>(std::min(cur_khz, max_khz));
        sum_max_khz += static_cast<double>(max_khz);
    }

    if (readable_cores > 0 && sum_max_khz > 0.0) {
        double pct = (sum_cur_khz * 100.0) / sum_max_khz;
        *out_pct = std::max(0.0, std::min(100.0, pct));
        return true;
    }
    return false;
}

struct InferencePerfTracker {
    double n_cores = 1.0;
    uint64_t start_wall_ns = 0ULL;
    uint64_t start_proc_ns = 0ULL;
    uint64_t win_wall_ns = 0ULL;
    uint64_t win_proc_ns = 0ULL;
    double cpu_peak_pct = 0.0;
    double mem_sum_mb = 0.0;
    int mem_count = 0;
    double mem_peak_mb = 0.0;

    void Reset(double initial_asr_mem_mb) {
        n_cores = static_cast<double>(std::max(1, GetLogicalCores()));
        uint64_t w0 = MonotonicNs();
        uint64_t p0 = ProcessCpuTimeNs();
        start_wall_ns = w0;
        start_proc_ns = p0;
        win_wall_ns = w0;
        win_proc_ns = p0;
        cpu_peak_pct = 0.0;
        mem_sum_mb = initial_asr_mem_mb;
        mem_count = 1;
        mem_peak_mb = initial_asr_mem_mb;
    }

    bool SampleIfDue(double cur_asr_mem_mb, uint64_t min_window_ns, double *out_win_pct = nullptr) {
        uint64_t now_w = MonotonicNs();
        if (now_w <= win_wall_ns || (now_w - win_wall_ns) < min_window_ns) {
            return false;
        }
        uint64_t now_p = ProcessCpuTimeNs();
        double dt_w = static_cast<double>(now_w - win_wall_ns);
        double dt_p = static_cast<double>((now_p >= win_proc_ns) ? (now_p - win_proc_ns) : 0ULL);
        double win_pct = std::max(0.0, std::min(100.0, (dt_p / (dt_w * n_cores)) * 100.0));
        if (win_pct > cpu_peak_pct) {
            cpu_peak_pct = win_pct;
        }
        if (out_win_pct) {
            *out_win_pct = win_pct;
        }
        mem_sum_mb += cur_asr_mem_mb;
        mem_count += 1;
        if (cur_asr_mem_mb > mem_peak_mb) {
            mem_peak_mb = cur_asr_mem_mb;
        }
        win_wall_ns = now_w;
        win_proc_ns = now_p;
        return true;
    }

    double CurrentFullAvgCpuPct() const {
        uint64_t now_w = MonotonicNs();
        if (now_w <= start_wall_ns) return 0.0;
        uint64_t now_p = ProcessCpuTimeNs();
        double dt_w = static_cast<double>(now_w - start_wall_ns);
        double dt_p = static_cast<double>((now_p >= start_proc_ns) ? (now_p - start_proc_ns) : 0ULL);
        return std::max(0.0, std::min(100.0, (dt_p / (dt_w * n_cores)) * 100.0));
    }

    double CurrentAvgMemMb() const {
        return mem_sum_mb / static_cast<double>(std::max(1, mem_count));
    }

    void Finalize(double final_asr_mem_mb,
                  double *out_cpu_avg,
                  double *out_cpu_peak,
                  double *out_mem_avg,
                  double *out_mem_peak) {
        uint64_t end_w = MonotonicNs();
        uint64_t end_p = ProcessCpuTimeNs();
        if (end_w > win_wall_ns && (end_w - win_wall_ns) >= 2000000ULL) {
            double dt_w = static_cast<double>(end_w - win_wall_ns);
            double dt_p = static_cast<double>((end_p >= win_proc_ns) ? (end_p - win_proc_ns) : 0ULL);
            double win_pct = std::max(0.0, std::min(100.0, (dt_p / (dt_w * n_cores)) * 100.0));
            if (win_pct > cpu_peak_pct) {
                cpu_peak_pct = win_pct;
            }
        }
        mem_sum_mb += final_asr_mem_mb;
        mem_count += 1;
        if (final_asr_mem_mb > mem_peak_mb) {
            mem_peak_mb = final_asr_mem_mb;
        }

        uint64_t total_dt_w_ns = (end_w > start_wall_ns) ? (end_w - start_wall_ns) : 1ULL;
        double total_dt_w = static_cast<double>(total_dt_w_ns);
        double total_dt_p = static_cast<double>((end_p >= start_proc_ns) ? (end_p - start_proc_ns) : 0ULL);
        double avg_cpu = std::max(0.0, std::min(100.0, (total_dt_p / (total_dt_w * n_cores)) * 100.0));
        double peak_cpu = std::max(cpu_peak_pct, avg_cpu);
        double avg_mem = mem_sum_mb / static_cast<double>(std::max(1, mem_count));
        double peak_mem = std::max(mem_peak_mb, avg_mem);

        *out_cpu_avg = avg_cpu;
        *out_cpu_peak = peak_cpu;
        *out_mem_avg = avg_mem;
        *out_mem_peak = peak_mem;
    }
};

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
            uint8_t fmt_buf[40];
            memset(fmt_buf, 0, sizeof(fmt_buf));
            size_t to_read = std::min<size_t>(chunk_sz, sizeof(fmt_buf));
            if (chunk_sz < 16 || fread(fmt_buf, 1, to_read, fp) != to_read) {
                fclose(fp);
                return false;
            }
            memcpy(&audio_fmt, fmt_buf + 0, 2);
            memcpy(&channels, fmt_buf + 2, 2);
            memcpy(&sample_rate, fmt_buf + 4, 4);
            memcpy(&bits_per_sample, fmt_buf + 14, 2);
            if (audio_fmt == 0xFFFEu && to_read >= 26) {
                memcpy(&audio_fmt, fmt_buf + 24, 2);
            }
            if (chunk_sz > to_read) {
                fseek(fp, static_cast<long>(chunk_sz - to_read), SEEK_CUR);
            }
        } else if (memcmp(chunk_id, "data", 4) == 0) {
            if (channels == 0 || sample_rate == 0) {
                fclose(fp);
                return false;
            }
            if (audio_fmt == 1 && bits_per_sample == 16) {
                size_t total_i16 = chunk_sz / sizeof(int16_t);
                std::vector<int16_t> raw(total_i16);
                size_t got = fread(raw.data(), sizeof(int16_t), total_i16, fp);
                size_t frames = got / channels;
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
            } else if (audio_fmt == 1 && bits_per_sample == 24) {
                size_t bytes_per_frame = 3u * channels;
                size_t max_frames = chunk_sz / bytes_per_frame;
                std::vector<uint8_t> raw(max_frames * bytes_per_frame);
                size_t got_bytes = fread(raw.data(), 1, raw.size(), fp);
                size_t frames = got_bytes / bytes_per_frame;
                mono.resize(frames);
                const float inv24 = 1.0f / 8388608.0f;
                for (size_t i = 0; i < frames; ++i) {
                    float acc = 0.0f;
                    for (uint16_t c = 0; c < channels; ++c) {
                        const uint8_t *p = &raw[(i * channels + c) * 3u];
                        int32_t s = static_cast<int32_t>(p[0]) |
                                    (static_cast<int32_t>(p[1]) << 8) |
                                    (static_cast<int32_t>(static_cast<int8_t>(p[2])) << 16);
                        acc += static_cast<float>(s) * inv24;
                    }
                    mono[i] = acc / static_cast<float>(channels);
                }
            } else if (audio_fmt == 1 && bits_per_sample == 8) {
                std::vector<uint8_t> raw(chunk_sz);
                size_t got = fread(raw.data(), 1, chunk_sz, fp);
                size_t frames = got / channels;
                mono.resize(frames);
                for (size_t i = 0; i < frames; ++i) {
                    float acc = 0.0f;
                    for (uint16_t c = 0; c < channels; ++c) {
                        acc += (static_cast<int>(raw[i * channels + c]) - 128) / 128.0f;
                    }
                    mono[i] = acc / static_cast<float>(channels);
                }
            } else if (audio_fmt == 3 && bits_per_sample == 32) {
                size_t total_f32 = chunk_sz / sizeof(float);
                std::vector<float> raw(total_f32);
                size_t got = fread(raw.data(), sizeof(float), total_f32, fp);
                size_t frames = got / channels;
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
    bool is_cjk = false;
    double cold_load_ms = 0.0;

    // Isolated ASR memory baseline anchored before run / after load
    double base_asr_mem_mb = 0.0;
    double base_rss_mb = 0.0;

    const SherpaMnnOnlineRecognizer *online_rec = nullptr;
    const SherpaMnnOfflineRecognizer *offline_rec = nullptr;
    const SherpaMnnVoiceActivityDetector *stream_vad = nullptr;
    const SherpaMnnOnlineStream *live_stream = nullptr;

    // Live / File streaming session state
    std::string finalized_text;
    std::string partial_text;
    double stream_compute_ms = 0.0;
    double stream_audio_ms = 0.0;
    double first_token_latency_ms = -1.0;
    double speech_onset_wall_ms = -1.0;
    bool got_first_token = false;
    bool stream_has_speech_since_reset = false;
    int endpoint_count = 0;

    bool stream_is_realtime_mic = true;
    InferencePerfTracker stream_perf;
    double stream_cpu_current_pct = 0.0;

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

    double CurrentAsrMemMbLocked() const {
        double cur_rss = ReadProcessRssMbFast();
        double delta = (base_rss_mb > 0.0 && cur_rss > base_rss_mb) ? (cur_rss - base_rss_mb) : 0.0;
        return std::max(0.0, base_asr_mem_mb + delta);
    }

    const SherpaMnnVoiceActivityDetector *CreateVadInstance() const {
        if (vad_path.empty()) return nullptr;
        SherpaMnnVadModelConfig vad_cfg;
        memset(&vad_cfg, 0, sizeof(vad_cfg));
        vad_cfg.silero_vad.model = vad_path.c_str();
        vad_cfg.silero_vad.threshold = 0.50f;
        vad_cfg.silero_vad.min_silence_duration = 0.25f;
        vad_cfg.silero_vad.min_speech_duration = 0.15f;
        vad_cfg.silero_vad.window_size = 512;
        vad_cfg.silero_vad.max_speech_duration = 20.0f;
        vad_cfg.sample_rate = 16000;
        vad_cfg.num_threads = 1;
        vad_cfg.provider = "cpu";
        vad_cfg.debug = 0;
        return SherpaMnnCreateVoiceActivityDetector(&vad_cfg, 60.0f);
    }

    std::string DecodeWholeSegmentLocked(const float *samples, int32_t n, InferencePerfTracker *perf) {
        if (n <= 0 || !samples) return "";
        if (online_rec) {
            const SherpaMnnOnlineStream *s = SherpaMnnCreateOnlineStream(online_rec);
            if (!s) return "";
            SherpaMnnOnlineStreamAcceptWaveform(s, 16000, samples, n);
            std::vector<float> tail_zeros(24000, 0.0f);  // 1.5s tail flush matching official model card
            SherpaMnnOnlineStreamAcceptWaveform(s, 16000, tail_zeros.data(), static_cast<int32_t>(tail_zeros.size()));
            if (perf) {
                perf->SampleIfDue(CurrentAsrMemMbLocked(), 2000000ULL);
            }
            SherpaMnnOnlineStreamInputFinished(s);
            while (SherpaMnnIsOnlineStreamReady(online_rec, s)) {
                SherpaMnnDecodeOnlineStream(online_rec, s);
                if (perf) {
                    perf->SampleIfDue(CurrentAsrMemMbLocked(), 5000000ULL);
                }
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
            if (perf) {
                perf->SampleIfDue(CurrentAsrMemMbLocked(), 2000000ULL);
            }
            SherpaMnnDecodeOfflineStream(offline_rec, s);
            if (perf) {
                perf->SampleIfDue(CurrentAsrMemMbLocked(), 5000000ULL);
            }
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
        return is_cjk ? (finalized_text + partial_text) : (finalized_text + " " + partial_text);
    }

    void AppendFinalizedUtterance(const std::string &utt) {
        if (utt.empty()) return;
        if (!finalized_text.empty() && !is_cjk) {
            finalized_text += " ";
        }
        finalized_text += utt;
    }

    void ResetStreamStateLocked(bool realtime_mic) {
        if (live_stream) {
            SherpaMnnDestroyOnlineStream(live_stream);
            live_stream = nullptr;
        }
        if (online_rec) {
            live_stream = SherpaMnnCreateOnlineStream(online_rec);
        }
        if (stream_vad) {
            SherpaMnnVoiceActivityDetectorReset(stream_vad);
        }
        finalized_text.clear();
        partial_text.clear();
        stream_compute_ms = 0.0;
        stream_audio_ms = 0.0;
        first_token_latency_ms = -1.0;
        speech_onset_wall_ms = -1.0;
        got_first_token = false;
        stream_has_speech_since_reset = false;
        endpoint_count = 0;
        stream_is_realtime_mic = realtime_mic;
        stream_cpu_current_pct = 0.0;
        stream_perf.Reset(CurrentAsrMemMbLocked());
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

    double rss_before = ReadProcessRssMbFast();

    // MNN 3.6.2 MNN::ThreadPool::init(numThreads) is a once-per-process singleton capped to the
    // first session's num_threads (>1). Pre-warm to max(threads, 4) after UI baseline is recorded
    // so interactive 2T -> 4T -> 1T switching scales cleanly within a single PID.
    static std::mutex g_mnn_pool_mu;
    static bool g_mnn_pool_warmed = false;
    {
        std::lock_guard<std::mutex> pool_lock(g_mnn_pool_mu);
        if (!g_mnn_pool_warmed && !vad_path.empty()) {
            SherpaMnnVadModelConfig warm_cfg;
            memset(&warm_cfg, 0, sizeof(warm_cfg));
            warm_cfg.silero_vad.model = vad_path.c_str();
            warm_cfg.silero_vad.threshold = 0.50f;
            warm_cfg.silero_vad.min_silence_duration = 0.25f;
            warm_cfg.silero_vad.min_speech_duration = 0.15f;
            warm_cfg.silero_vad.window_size = 512;
            warm_cfg.silero_vad.max_speech_duration = 20.0f;
            warm_cfg.sample_rate = 16000;
            warm_cfg.num_threads = std::max(threads, 4);
            warm_cfg.provider = "cpu";
            warm_cfg.debug = 0;
            const SherpaMnnVoiceActivityDetector *warm_vad =
                    SherpaMnnCreateVoiceActivityDetector(&warm_cfg, 1.0f);
            if (warm_vad) {
                SherpaMnnDestroyVoiceActivityDetector(warm_vad);
                g_mnn_pool_warmed = true;
                LOGI("Pre-warmed MNN::ThreadPool singleton capacity to %d threads",
                     warm_cfg.num_threads);
            }
        }
    }

    auto *ctx = new VoxNexusAsrContext();
    ctx->model_dir = model_dir;
    ctx->vad_path = vad_path;
    ctx->num_threads = threads;

    double t0 = NowMs();

    const float blank_penalty = InferDefaultBlankPenalty(tok);
    ctx->is_cjk = (blank_penalty > 0.0f);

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
    online_cfg.model_config.model_type = "zipformer2";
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

    double rss_after = ReadProcessRssMbFast();
    ctx->base_rss_mb = rss_after;
    ctx->base_asr_mem_mb = std::max(0.0, rss_after - rss_before);

    LOGI("Loaded VoxNexus-sherpa-mnn engine in %.2f ms (threads=%d, vad=%s, rss_delta=%.1f MB)",
         ctx->cold_load_ms, threads, ctx->stream_vad ? "enabled" : "disabled", ctx->base_asr_mem_mb);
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
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeSetMemoryBaseline(
        JNIEnv * /*env*/,
        jclass /*cls*/,
        jlong handle,
        jdouble baseAsrMemMb,
        jdouble baseRssMb) {
    VoxNexusAsrContext *ctx = FromHandle(handle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->mu);
    ctx->base_asr_mem_mb = std::max(0.0, static_cast<double>(baseAsrMemMb));
    ctx->base_rss_mb = (baseRssMb > 0.0) ? static_cast<double>(baseRssMb) : ReadProcessRssMbFast();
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
    ctx->ResetStreamStateLocked(true);
}

extern "C" JNIEXPORT void JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeStartStreamMode(
        JNIEnv * /*env*/,
        jclass /*cls*/,
        jlong handle,
        jboolean realtimeMic) {
    VoxNexusAsrContext *ctx = FromHandle(handle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->mu);
    ctx->ResetStreamStateLocked(realtimeMic != JNI_FALSE);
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

    if (vad_detected || vad_endpoint_triggered) {
        ctx->stream_has_speech_since_reset = true;
    }

    const uint64_t win_ns = ctx->stream_is_realtime_mic ? 40000000ULL : 5000000ULL;

    if (ctx->online_rec && ctx->live_stream) {
        SherpaMnnOnlineStreamAcceptWaveform(ctx->live_stream, 16000, samples.data(), n);
        while (SherpaMnnIsOnlineStreamReady(ctx->online_rec, ctx->live_stream)) {
            SherpaMnnDecodeOnlineStream(ctx->online_rec, ctx->live_stream);
            if (!ctx->stream_is_realtime_mic) {
                double win_pct = 0.0;
                if (ctx->stream_perf.SampleIfDue(ctx->CurrentAsrMemMbLocked(), win_ns, &win_pct)) {
                    ctx->stream_cpu_current_pct = win_pct;
                }
            }
        }
        const SherpaMnnOnlineRecognizerResult *res =
                SherpaMnnGetOnlineStreamResult(ctx->online_rec, ctx->live_stream);
        std::string cur = res ? TrimText(res->text) : "";
        if (res) SherpaMnnDestroyOnlineRecognizerResult(res);

        if (!cur.empty() && !ctx->got_first_token) {
            ctx->got_first_token = true;
            ctx->first_token_latency_ms = ctx->stream_compute_ms + (NowMs() - t0);
        }
        ctx->partial_text = cur;

        bool rec_endpoint = SherpaMnnOnlineStreamIsEndpoint(ctx->online_rec, ctx->live_stream) != 0;
        if (vad_endpoint_triggered && (!ctx->partial_text.empty() ||
                                       SherpaMnnIsOnlineStreamReady(ctx->online_rec, ctx->live_stream) != 0 ||
                                       ctx->stream_has_speech_since_reset)) {
            static const std::vector<float> kEndpointTailZeros(9600, 0.0f);  // 0.60s right-context flush
            SherpaMnnOnlineStreamAcceptWaveform(
                    ctx->live_stream, 16000, kEndpointTailZeros.data(),
                    static_cast<int32_t>(kEndpointTailZeros.size()));
            while (SherpaMnnIsOnlineStreamReady(ctx->online_rec, ctx->live_stream)) {
                SherpaMnnDecodeOnlineStream(ctx->online_rec, ctx->live_stream);
                if (!ctx->stream_is_realtime_mic) {
                    double win_pct = 0.0;
                    if (ctx->stream_perf.SampleIfDue(ctx->CurrentAsrMemMbLocked(), win_ns, &win_pct)) {
                        ctx->stream_cpu_current_pct = win_pct;
                    }
                }
            }
            const SherpaMnnOnlineRecognizerResult *ep_res =
                    SherpaMnnGetOnlineStreamResult(ctx->online_rec, ctx->live_stream);
            cur = ep_res ? TrimText(ep_res->text) : "";
            if (ep_res) SherpaMnnDestroyOnlineRecognizerResult(ep_res);
            if (!cur.empty() && !ctx->got_first_token) {
                ctx->got_first_token = true;
                ctx->first_token_latency_ms = ctx->stream_compute_ms + (NowMs() - t0);
            }
            ctx->partial_text = cur;
        }

        if (rec_endpoint || vad_endpoint_triggered) {
            if (!ctx->partial_text.empty()) {
                ctx->AppendFinalizedUtterance(ctx->partial_text);
                ctx->partial_text.clear();
                ctx->endpoint_count += 1;
            }
            if (!ctx->finalized_text.empty() || vad_endpoint_triggered) {
                SherpaMnnOnlineStreamReset(ctx->online_rec, ctx->live_stream);
                ctx->stream_has_speech_since_reset = false;
            }
        }
    }

    double chunk_ms = NowMs() - t0;
    ctx->stream_compute_ms += chunk_ms;
    ctx->stream_audio_ms += static_cast<double>(n) * 1000.0 / 16000.0;
    double rtf = (ctx->stream_audio_ms > 0.0) ? (ctx->stream_compute_ms / ctx->stream_audio_ms) : 0.0;

    double win_pct = 0.0;
    if (ctx->stream_perf.SampleIfDue(ctx->CurrentAsrMemMbLocked(), win_ns, &win_pct)) {
        ctx->stream_cpu_current_pct = win_pct;
    }
    double avg_cpu = ctx->stream_perf.CurrentFullAvgCpuPct();
    double peak_cpu = std::max(ctx->stream_perf.cpu_peak_pct, avg_cpu);
    double avg_mem = ctx->stream_perf.CurrentAvgMemMb();
    double peak_mem = std::max(ctx->stream_perf.mem_peak_mb, avg_mem);

    if (jOutMetrics) {
        jsize mlen = env->GetArrayLength(jOutMetrics);
        if (mlen >= 6) {
            jdouble m[11];
            m[0] = rtf;
            m[1] = ctx->first_token_latency_ms;
            m[2] = ctx->stream_compute_ms;
            m[3] = ctx->stream_audio_ms;
            m[4] = vad_detected ? 1.0 : 0.0;
            m[5] = static_cast<double>(ctx->endpoint_count);
            if (mlen >= 11) {
                m[6] = ctx->stream_cpu_current_pct;
                m[7] = avg_cpu;
                m[8] = peak_cpu;
                m[9] = avg_mem;
                m[10] = peak_mem;
                env->SetDoubleArrayRegion(jOutMetrics, 0, 11, m);
            } else {
                env->SetDoubleArrayRegion(jOutMetrics, 0, 6, m);
            }
        }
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

    const uint64_t win_ns = ctx->stream_is_realtime_mic ? 40000000ULL : 5000000ULL;

    if (ctx->online_rec && ctx->live_stream) {
        std::vector<float> tail_zeros(24000, 0.0f);  // 1.5s tail flush matching official model card
        SherpaMnnOnlineStreamAcceptWaveform(
                ctx->live_stream, 16000, tail_zeros.data(), static_cast<int32_t>(tail_zeros.size()));
        SherpaMnnOnlineStreamInputFinished(ctx->live_stream);
        while (SherpaMnnIsOnlineStreamReady(ctx->online_rec, ctx->live_stream)) {
            SherpaMnnDecodeOnlineStream(ctx->online_rec, ctx->live_stream);
            ctx->stream_perf.SampleIfDue(ctx->CurrentAsrMemMbLocked(), win_ns);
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
        ctx->stream_has_speech_since_reset = false;
    }

    ctx->stream_compute_ms += (NowMs() - t0);
    double rtf = (ctx->stream_audio_ms > 0.0) ? (ctx->stream_compute_ms / ctx->stream_audio_ms) : 0.0;

    double avg_cpu = 0.0, peak_cpu = 0.0, avg_mem = 0.0, peak_mem = 0.0;
    ctx->stream_perf.Finalize(ctx->CurrentAsrMemMbLocked(), &avg_cpu, &peak_cpu, &avg_mem, &peak_mem);

    std::string combined = ctx->BuildCombinedTranscript();
    int vad_segs = std::max(ctx->endpoint_count, combined.empty() ? 0 : 1);

    if (jOutMetrics) {
        jsize mlen = env->GetArrayLength(jOutMetrics);
        if (mlen >= 6) {
            jdouble m[11];
            m[0] = rtf;
            m[1] = (ctx->first_token_latency_ms >= 0.0) ? ctx->first_token_latency_ms : ctx->stream_compute_ms;
            m[2] = ctx->stream_compute_ms;
            m[3] = ctx->stream_audio_ms;
            m[4] = 0.0;
            m[5] = static_cast<double>(vad_segs);
            if (mlen >= 11) {
                m[6] = avg_cpu;
                m[7] = avg_cpu;
                m[8] = peak_cpu;
                m[9] = avg_mem;
                m[10] = peak_mem;
                env->SetDoubleArrayRegion(jOutMetrics, 0, 11, m);
            } else {
                env->SetDoubleArrayRegion(jOutMetrics, 0, 6, m);
            }
        }
    }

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

    InferencePerfTracker perf;
    perf.Reset(ctx->CurrentAsrMemMbLocked());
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
        size_t step_cnt = 0;
        while (pos < audio_16k.size()) {
            size_t chunk = std::min(win, audio_16k.size() - pos);
            SherpaMnnVoiceActivityDetectorAcceptWaveform(vad, audio_16k.data() + pos, static_cast<int32_t>(chunk));
            pos += chunk;
            if ((++step_cnt & 7u) == 0u) {
                perf.SampleIfDue(ctx->CurrentAsrMemMbLocked(), 5000000ULL);
            }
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
        perf.SampleIfDue(ctx->CurrentAsrMemMbLocked(), 2000000ULL);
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
                segments[i].pcm.data(), static_cast<int32_t>(segments[i].pcm.size()), &perf);
        if (!txt.empty()) {
            if (joined_text.tellp() > 0 && !ctx->is_cjk) {
                joined_text << " ";
            }
            joined_text << txt;
        }
    }

    double compute_ms = NowMs() - t0;
    double rtf = (audio_ms > 0.0) ? (compute_ms / audio_ms) : 0.0;
    double speech_ms = speech_samples * 1000.0 / 16000.0;

    double avg_cpu = 0.0, peak_cpu = 0.0, avg_mem = 0.0, peak_mem = 0.0;
    perf.Finalize(ctx->CurrentAsrMemMbLocked(), &avg_cpu, &peak_cpu, &avg_mem, &peak_mem);

    if (jOutMetrics) {
        jsize mlen = env->GetArrayLength(jOutMetrics);
        if (mlen >= 5) {
            jdouble m[9];
            m[0] = rtf;
            m[1] = compute_ms;
            m[2] = audio_ms;
            m[3] = static_cast<double>(std::max(1, vad_seg_count));
            m[4] = speech_ms;
            if (mlen >= 9) {
                m[5] = avg_cpu;
                m[6] = peak_cpu;
                m[7] = avg_mem;
                m[8] = peak_mem;
                env->SetDoubleArrayRegion(jOutMetrics, 0, 9, m);
            } else {
                env->SetDoubleArrayRegion(jOutMetrics, 0, 5, m);
            }
        }
    }

    std::string final_str = joined_text.str();
    return env->NewStringUTF(final_str.c_str());
}

extern "C" JNIEXPORT jlong JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeMonotonicNs(
        JNIEnv * /*env*/,
        jclass /*cls*/) {
    return static_cast<jlong>(MonotonicNs());
}

extern "C" JNIEXPORT jlong JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeProcessCpuTimeNs(
        JNIEnv * /*env*/,
        jclass /*cls*/) {
    return static_cast<jlong>(ProcessCpuTimeNs());
}

extern "C" JNIEXPORT jint JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeGetLogicalCores(
        JNIEnv * /*env*/,
        jclass /*cls*/) {
    return static_cast<jint>(GetLogicalCores());
}

extern "C" JNIEXPORT jdouble JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeReadProcessRssMb(
        JNIEnv * /*env*/,
        jclass /*cls*/) {
    return static_cast<jdouble>(ReadProcessRssMbFast());
}

extern "C" JNIEXPORT jint JNICALL
Java_ai_voxnexus_asr_demo_VoxNexusAsrBridge_nativeSampleSystemCpu(
        JNIEnv *env,
        jclass /*cls*/,
        jlongArray ioProcStatTicks,
        jdoubleArray outPct) {
    static bool s_logged_mode = false;
    uint64_t busy = 0ULL;
    uint64_t total = 0ULL;

    if (ReadProcStatCpuTicks(&busy, &total)) {
        double pct = -1.0;
        if (ioProcStatTicks && env->GetArrayLength(ioProcStatTicks) >= 2) {
            jlong prev[2] = {0, 0};
            env->GetLongArrayRegion(ioProcStatTicks, 0, 2, prev);
            uint64_t prev_b = static_cast<uint64_t>(std::max<jlong>(0, prev[0]));
            uint64_t prev_t = static_cast<uint64_t>(std::max<jlong>(0, prev[1]));
            if (prev_t > 0ULL && total > prev_t) {
                double db = static_cast<double>((busy >= prev_b) ? (busy - prev_b) : 0ULL);
                double dt = static_cast<double>(total - prev_t);
                pct = std::max(0.0, std::min(100.0, (db * 100.0) / dt));
            }
            prev[0] = static_cast<jlong>(busy);
            prev[1] = static_cast<jlong>(total);
            env->SetLongArrayRegion(ioProcStatTicks, 0, 2, prev);
        }
        if (outPct && env->GetArrayLength(outPct) >= 1) {
            jdouble out_v = pct;
            env->SetDoubleArrayRegion(outPct, 0, 1, &out_v);
        }
        if (!s_logged_mode) {
            s_logged_mode = true;
            LOGI("System CPU telemetry source: /proc/stat (%d logical cores)", GetLogicalCores());
        }
        return kSysCpuProcStat;
    }

    double freq_pct = 0.0;
    if (ReadCpuFreqWeightedPercent(&freq_pct)) {
        if (outPct && env->GetArrayLength(outPct) >= 1) {
            jdouble out_v = freq_pct;
            env->SetDoubleArrayRegion(outPct, 0, 1, &out_v);
        }
        if (!s_logged_mode) {
            s_logged_mode = true;
            LOGI("System CPU telemetry source: cpufreq scaling_cur_freq/cpuinfo_max_freq (%.1f%%, %d logical cores)",
                 freq_pct, GetLogicalCores());
        }
        return kSysCpuCpuFreq;
    }

    if (outPct && env->GetArrayLength(outPct) >= 1) {
        jdouble out_v = -1.0;
        env->SetDoubleArrayRegion(outPct, 0, 1, &out_v);
    }
    if (!s_logged_mode) {
        s_logged_mode = true;
        LOGI("System CPU telemetry source: OS Isolated (/proc/stat and cpufreq SELinux-restricted, %d logical cores)",
             GetLogicalCores());
    }
    return kSysCpuIsolated;
}
