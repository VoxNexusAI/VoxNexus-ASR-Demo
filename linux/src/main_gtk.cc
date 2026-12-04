// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

#include <cairo.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gdk/gdk.h>
#include <gtk/gtk.h>
#include <limits.h>
#include <math.h>
#include <pango/pango.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <functional>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "sherpa-mnn/c-api/c-api.h"
#include "zip_extract.h"

namespace {

constexpr const char *kAppVersion = "0.1.0";
constexpr const char *kMnnVersion = "3.6.2";
constexpr const char *kHfOrgUrl = "https://huggingface.co/voxnexusai";
constexpr const char *kHfZhRepoUrl = "https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1";
constexpr const char *kHfEnRepoUrl = "https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1";
constexpr const char *kHfZhZipUrl =
    "https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1/resolve/main/VoxNexus-ASR-zh-mnn.zip";
constexpr const char *kHfEnZipUrl =
    "https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1/resolve/main/VoxNexus-ASR-en-mnn.zip";
constexpr const char *kCommercialUrl = "https://voxnexus.ai/community-license/register";

enum class AsrLang { kZh = 0, kEn = 1 };
enum class AsrMode { kStreaming = 0, kOffline = 1 };

int GetLinuxLogicalCores() {
  long n = sysconf(_SC_NPROCESSORS_ONLN);
  return (n > 0) ? static_cast<int>(n) : 1;
}

uint64_t MonotonicNs() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL +
         static_cast<uint64_t>(ts.tv_nsec);
}

double MonotonicMs() {
  return static_cast<double>(MonotonicNs()) * 1e-6;
}

uint64_t ProcessCpuTimeNs() {
  struct timespec ts;
  if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) {
    return 0;
  }
  return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL +
         static_cast<uint64_t>(ts.tv_nsec);
}

struct TelemetrySnapshot {
  double cold_load_ms = 0.0;
  double first_token_ms = 0.0;
  double decode_ms = 0.0;
  double audio_sec = 0.0;
  double rtf = 0.0;

  // ASR-isolated Memory (excludes GTK3 UI shell & OS RAM)
  double asr_mem_current_mb = 0.0;
  double asr_mem_avg_mb = 0.0;
  double asr_mem_peak_mb = 0.0;
  double ui_shell_mb = 0.0;
  double total_proc_mb = 0.0;
  bool mem_is_pss = true;

  // ASR-isolated CPU (0-100% normalized to total logical cores)
  double asr_cpu_current_pct = 0.0;
  double asr_cpu_avg_pct = 0.0;
  double asr_cpu_peak_pct = 0.0;
  double cpu_percent = 0.0;

  // System-wide Load (excluding ASR inference)
  double sys_cpu_other_pct = 0.0;
  int sys_logical_cores = GetLinuxLogicalCores();
  double sys_mem_used_gb = 0.0;
  double sys_mem_total_gb = 0.0;

  int vad_segments = 0;
  bool has_run = false;
  bool last_run_was_file = false;
};

struct CaseResult {
  std::string case_id;
  std::string language;
  std::string mode;
  std::string transcript;
  TelemetrySnapshot telemetry;
  bool license_present = false;
  bool notice_present = false;
  bool passed = false;
};

struct ModelStatus {
  bool installed = false;
  bool has_license = false;
  bool has_notice = false;
  int64_t total_bytes = 0;
  std::string dir_path;
};

struct CliOptions {
  std::string import_zip_zh;
  std::string import_zip_en;
  std::string autorun;
  std::string report_json;
  std::string screenshot_main;
  std::string screenshot_zh;
  std::string screenshot_en;
  std::string screenshot_models;
  int threads = 2;
};

std::string Iso8601UtcNow() {
  time_t now = time(nullptr);
  struct tm gm_tm;
  gmtime_r(&now, &gm_tm);
  char buf[64];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &gm_tm);
  return std::string(buf);
}

bool FileExists(const std::string &path) {
  if (path.empty()) return false;
  struct stat st;
  return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

int64_t FileSize(const std::string &path) {
  struct stat st;
  if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return 0;
  return static_cast<int64_t>(st.st_size);
}

bool MkdirRecursive(const std::string &dir_path) {
  if (dir_path.empty()) return false;
  std::string tmp = dir_path;
  while (tmp.size() > 1 && tmp.back() == '/') tmp.pop_back();
  for (size_t i = 1; i < tmp.size(); ++i) {
    if (tmp[i] == '/') {
      tmp[i] = '\0';
      if (mkdir(tmp.c_str(), 0755) != 0 && errno != EEXIST) return false;
      tmp[i] = '/';
    }
  }
  return (mkdir(tmp.c_str(), 0755) == 0 || errno == EEXIST);
}

bool CopyFileBinary(const std::string &src, const std::string &dst) {
  if (src == dst) return true;
  std::ifstream in(src, std::ios::binary);
  if (!in.is_open()) return false;
  std::ofstream out(dst, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) return false;
  out << in.rdbuf();
  return out.good();
}

std::string ReadTextFile(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) return "";
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

size_t ReadProcSmallFile(const char *path, char *buf, size_t cap) {
  if (!buf || cap == 0) return 0;
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    buf[0] = '\0';
    return 0;
  }
  size_t total = 0;
  while (total + 1 < cap) {
    ssize_t n = read(fd, buf + total, cap - 1 - total);
    if (n <= 0) break;
    total += static_cast<size_t>(n);
  }
  close(fd);
  buf[total] = '\0';
  return total;
}

std::string TrimString(const std::string &s) {
  size_t b = 0;
  while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
  size_t e = s.size();
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) {
    --e;
  }
  return s.substr(b, e - b);
}

std::string ToLowerAscii(std::string s) {
  for (char &c : s) {
    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  }
  return s;
}

std::string BaseName(const std::string &path) {
  size_t pos = path.find_last_of("/\\");
  return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

std::string DirName(const std::string &path) {
  size_t pos = path.find_last_of('/');
  if (pos == std::string::npos) return ".";
  if (pos == 0) return "/";
  return path.substr(0, pos);
}

std::string JsonEscape(const std::string &s) {
  std::ostringstream out;
  for (unsigned char c : s) {
    switch (c) {
      case '"': out << "\\\""; break;
      case '\\': out << "\\\\"; break;
      case '\b': out << "\\b"; break;
      case '\f': out << "\\f"; break;
      case '\n': out << "\\n"; break;
      case '\r': out << "\\r"; break;
      case '\t': out << "\\t"; break;
      default:
        if (c < 0x20) {
          out << "\\u" << std::hex << std::setw(4) << std::setfill('0')
              << static_cast<int>(c) << std::dec;
        } else {
          out << static_cast<char>(c);
        }
    }
  }
  return out.str();
}

// Reads Linux process memory in MiB: prefers Pss from /proc/self/smaps_rollup,
// falling back to VmRSS from /proc/self/status.
double ReadLinuxMemoryMb(bool *is_pss_out) {
  char buf[4096];
  if (ReadProcSmallFile("/proc/self/smaps_rollup", buf, sizeof(buf)) > 0) {
    const char *p = strstr(buf, "Pss:");
    if (p) {
      long kb = 0;
      if (sscanf(p + 4, "%ld", &kb) == 1 && kb > 0) {
        if (is_pss_out) *is_pss_out = true;
        return static_cast<double>(kb) / 1024.0;
      }
    }
  }
  if (ReadProcSmallFile("/proc/self/status", buf, sizeof(buf)) > 0) {
    const char *p = strstr(buf, "VmRSS:");
    if (p) {
      long kb = 0;
      if (sscanf(p + 6, "%ld", &kb) == 1 && kb > 0) {
        if (is_pss_out) *is_pss_out = false;
        return static_cast<double>(kb) / 1024.0;
      }
    }
  }
  if (is_pss_out) *is_pss_out = false;
  return 0.0;
}

// Reads system-wide RAM usage (MemTotal - MemAvailable) in GiB from /proc/meminfo.
void ReadLinuxSystemMemoryGb(double *out_used_gb, double *out_total_gb) {
  if (out_used_gb) *out_used_gb = 0.0;
  if (out_total_gb) *out_total_gb = 0.0;

  char buf[4096];
  if (ReadProcSmallFile("/proc/meminfo", buf, sizeof(buf)) == 0) return;

  long long mem_total_kb = 0;
  long long mem_avail_kb = -1;
  long long mem_free_kb = 0;
  long long buffers_kb = 0;
  long long cached_kb = 0;

  const char *line = buf;
  while (*line) {
    const char *nl = strchr(line, '\n');
    if (strncmp(line, "MemTotal:", 9) == 0) {
      sscanf(line + 9, "%lld", &mem_total_kb);
    } else if (strncmp(line, "MemAvailable:", 13) == 0) {
      sscanf(line + 13, "%lld", &mem_avail_kb);
    } else if (strncmp(line, "MemFree:", 8) == 0) {
      sscanf(line + 8, "%lld", &mem_free_kb);
    } else if (strncmp(line, "Buffers:", 8) == 0) {
      sscanf(line + 8, "%lld", &buffers_kb);
    } else if (strncmp(line, "Cached:", 7) == 0) {
      sscanf(line + 7, "%lld", &cached_kb);
    }
    if (!nl) break;
    line = nl + 1;
  }

  if (mem_total_kb > 0) {
    long long avail = (mem_avail_kb >= 0) ? mem_avail_kb : (mem_free_kb + buffers_kb + cached_kb);
    long long used = std::max<long long>(0, mem_total_kb - avail);
    if (out_total_gb) *out_total_gb = static_cast<double>(mem_total_kb) / (1024.0 * 1024.0);
    if (out_used_gb) *out_used_gb = static_cast<double>(used) / (1024.0 * 1024.0);
  }
}

// Reads aggregate host CPU ticks from /proc/stat:
// busy = user + nice + system + irq + softirq + steal; total = busy + idle + iowait.
void ReadLinuxHostCpuTicks(uint64_t *out_busy, uint64_t *out_total) {
  if (out_busy) *out_busy = 0;
  if (out_total) *out_total = 0;

  char buf[1024];
  if (ReadProcSmallFile("/proc/stat", buf, sizeof(buf)) == 0) return;
  if (strncmp(buf, "cpu ", 4) != 0) return;

  unsigned long long user = 0, nice_v = 0, sys = 0, idle = 0;
  unsigned long long iowait = 0, irq = 0, softirq = 0, steal = 0;
  int n = sscanf(buf + 4, "%llu %llu %llu %llu %llu %llu %llu %llu",
                 &user, &nice_v, &sys, &idle, &iowait, &irq, &softirq, &steal);
  if (n >= 4) {
    uint64_t busy = static_cast<uint64_t>(user + nice_v + sys + irq + softirq + steal);
    uint64_t total = busy + static_cast<uint64_t>(idle + iowait);
    if (out_busy) *out_busy = busy;
    if (out_total) *out_total = total;
  }
}

struct PerfFinalizeResult {
  double cpu_avg_pct = 0.0;
  double cpu_peak_pct = 0.0;
  double mem_avg_mb = 0.0;
  double mem_peak_mb = 0.0;
  bool has_sys_other = false;
  double sys_other_cpu_pct = 0.0;
};

class InferencePerfTracker {
 public:
  explicit InferencePerfTracker(double initial_asr_mem_mb)
      : n_cores_(static_cast<double>(std::max(1, GetLinuxLogicalCores()))),
        start_wall_ns_(MonotonicNs()),
        start_proc_cpu_ns_(ProcessCpuTimeNs()),
        win_start_wall_ns_(start_wall_ns_),
        win_start_proc_cpu_ns_(start_proc_cpu_ns_),
        mem_sum_mb_(initial_asr_mem_mb),
        mem_peak_mb_(initial_asr_mem_mb) {
    ReadLinuxHostCpuTicks(&start_host_busy_, &start_host_total_);
  }

  template <typename MemFn>
  void SampleIfDue(MemFn &&read_asr_mem_mb, uint64_t min_window_ns = 5000000ULL) {
    uint64_t now_w = MonotonicNs();
    if (now_w < win_start_wall_ns_ || (now_w - win_start_wall_ns_) < min_window_ns) {
      return;
    }
    uint64_t now_p = ProcessCpuTimeNs();
    double dt_w = static_cast<double>(now_w - win_start_wall_ns_);
    double dt_p = static_cast<double>(now_p >= win_start_proc_cpu_ns_
                                          ? (now_p - win_start_proc_cpu_ns_)
                                          : 0ULL);
    double win_pct = std::min(100.0, std::max(0.0, (dt_p / (dt_w * n_cores_)) * 100.0));
    if (win_pct > cpu_peak_pct_) {
      cpu_peak_pct_ = win_pct;
    }
    double m = read_asr_mem_mb();
    mem_sum_mb_ += m;
    ++mem_count_;
    if (m > mem_peak_mb_) {
      mem_peak_mb_ = m;
    }
    win_start_wall_ns_ = now_w;
    win_start_proc_cpu_ns_ = now_p;
  }

  PerfFinalizeResult Finalize(double final_asr_mem_mb) {
    uint64_t end_w = MonotonicNs();
    uint64_t end_p = ProcessCpuTimeNs();
    if (end_w > win_start_wall_ns_ && (end_w - win_start_wall_ns_) >= 2000000ULL) {
      double dt_w = static_cast<double>(end_w - win_start_wall_ns_);
      double dt_p = static_cast<double>(end_p >= win_start_proc_cpu_ns_
                                            ? (end_p - win_start_proc_cpu_ns_)
                                            : 0ULL);
      double win_pct = std::min(100.0, std::max(0.0, (dt_p / (dt_w * n_cores_)) * 100.0));
      if (win_pct > cpu_peak_pct_) {
        cpu_peak_pct_ = win_pct;
      }
    }
    mem_sum_mb_ += final_asr_mem_mb;
    ++mem_count_;
    if (final_asr_mem_mb > mem_peak_mb_) {
      mem_peak_mb_ = final_asr_mem_mb;
    }

    double total_dt_w =
        static_cast<double>(std::max<uint64_t>(1ULL, end_w >= start_wall_ns_ ? (end_w - start_wall_ns_) : 1ULL));
    double total_dt_p =
        static_cast<double>(end_p >= start_proc_cpu_ns_ ? (end_p - start_proc_cpu_ns_) : 0ULL);
    double avg_cpu = std::min(100.0, std::max(0.0, (total_dt_p / (total_dt_w * n_cores_)) * 100.0));
    double peak_cpu = std::max(cpu_peak_pct_, avg_cpu);
    double avg_mem = mem_sum_mb_ / static_cast<double>(std::max(1, mem_count_));
    double peak_mem = std::max(mem_peak_mb_, avg_mem);

    PerfFinalizeResult out;
    out.cpu_avg_pct = avg_cpu;
    out.cpu_peak_pct = peak_cpu;
    out.mem_avg_mb = avg_mem;
    out.mem_peak_mb = peak_mem;

    uint64_t hb1 = 0, ht1 = 0;
    ReadLinuxHostCpuTicks(&hb1, &ht1);
    if (ht1 > start_host_total_) {
      double db = static_cast<double>(hb1 >= start_host_busy_ ? (hb1 - start_host_busy_) : 0ULL);
      double dt = static_cast<double>(ht1 - start_host_total_);
      double host_total_pct = std::min(100.0, std::max(0.0, (db / dt) * 100.0));
      out.has_sys_other = true;
      out.sys_other_cpu_pct = std::max(0.0, host_total_pct - avg_cpu);
    }
    return out;
  }

 private:
  double n_cores_ = 1.0;
  uint64_t start_wall_ns_ = 0;
  uint64_t start_proc_cpu_ns_ = 0;
  uint64_t win_start_wall_ns_ = 0;
  uint64_t win_start_proc_cpu_ns_ = 0;
  uint64_t start_host_busy_ = 0;
  uint64_t start_host_total_ = 0;
  double cpu_peak_pct_ = 0.0;
  double mem_sum_mb_ = 0.0;
  int mem_count_ = 1;
  double mem_peak_mb_ = 0.0;
};

// Robust RIFF WAVE reader with automatic mono downmix and linear resampling to 16 kHz.
bool LoadWavMono16k(const std::string &path, std::vector<float> *out_samples, std::string *err) {
  out_samples->clear();
  std::ifstream f(path, std::ios::binary | std::ios::ate);
  if (!f.is_open()) {
    if (err) *err = "Cannot open WAV file: " + path;
    return false;
  }
  std::streamsize sz = f.tellg();
  if (sz < 44) {
    if (err) *err = "WAV file too small: " + path;
    return false;
  }
  f.seekg(0, std::ios::beg);
  std::vector<uint8_t> buf(static_cast<size_t>(sz));
  if (!f.read(reinterpret_cast<char *>(buf.data()), sz)) {
    if (err) *err = "Failed reading WAV file bytes.";
    return false;
  }

  auto u16 = [&](size_t off) -> uint16_t {
    return static_cast<uint16_t>(buf[off]) | (static_cast<uint16_t>(buf[off + 1]) << 8);
  };
  auto u32 = [&](size_t off) -> uint32_t {
    return static_cast<uint32_t>(buf[off]) |
           (static_cast<uint32_t>(buf[off + 1]) << 8) |
           (static_cast<uint32_t>(buf[off + 2]) << 16) |
           (static_cast<uint32_t>(buf[off + 3]) << 24);
  };

  if (memcmp(buf.data(), "RIFF", 4) != 0 || memcmp(buf.data() + 8, "WAVE", 4) != 0) {
    if (err) *err = "Invalid RIFF/WAVE header in file: " + BaseName(path);
    return false;
  }

  uint16_t audio_fmt = 0;
  uint16_t channels = 0;
  uint32_t sample_rate = 0;
  uint16_t bits_per_sample = 0;
  const uint8_t *data_ptr = nullptr;
  size_t data_bytes = 0;

  size_t pos = 12;
  while (pos + 8 <= buf.size()) {
    uint32_t chunk_sz = u32(pos + 4);
    size_t payload = pos + 8;
    size_t payload_end = std::min(payload + static_cast<size_t>(chunk_sz), buf.size());
    if (memcmp(buf.data() + pos, "fmt ", 4) == 0 && chunk_sz >= 16 && payload + 16 <= buf.size()) {
      audio_fmt = u16(payload);
      channels = u16(payload + 2);
      sample_rate = u32(payload + 4);
      bits_per_sample = u16(payload + 14);
      if (audio_fmt == 0xFFFE && chunk_sz >= 40 && payload + 26 <= buf.size()) {
        audio_fmt = u16(payload + 24);
      }
    } else if (memcmp(buf.data() + pos, "data", 4) == 0) {
      data_ptr = buf.data() + payload;
      data_bytes = payload_end - payload;
      break;
    }
    pos = payload + static_cast<size_t>(chunk_sz) + (chunk_sz & 1u);
  }

  if (!data_ptr || data_bytes == 0 || channels == 0 || sample_rate == 0) {
    if (err) *err = "Missing fmt or data chunk in WAV file.";
    return false;
  }
  if (!((audio_fmt == 1 && bits_per_sample == 16) ||
        (audio_fmt == 3 && bits_per_sample == 32))) {
    if (err) *err = "Unsupported WAV encoding (expected 16-bit PCM or 32-bit float).";
    return false;
  }

  size_t bytes_per_sample = bits_per_sample / 8;
  size_t frame_stride = bytes_per_sample * channels;
  size_t frame_count = data_bytes / frame_stride;
  if (frame_count == 0) {
    if (err) *err = "WAV audio contains zero frames.";
    return false;
  }

  std::vector<float> mono(frame_count, 0.0f);
  for (size_t i = 0; i < frame_count; ++i) {
    float acc = 0.0f;
    for (uint16_t ch = 0; ch < channels; ++ch) {
      const uint8_t *sp = data_ptr + i * frame_stride + ch * bytes_per_sample;
      if (audio_fmt == 1) {
        int16_t v = static_cast<int16_t>(static_cast<uint16_t>(sp[0]) |
                                         (static_cast<uint16_t>(sp[1]) << 8));
        acc += static_cast<float>(v) / 32768.0f;
      } else {
        float fv = 0.0f;
        memcpy(&fv, sp, sizeof(float));
        acc += fv;
      }
    }
    mono[i] = acc / static_cast<float>(channels);
  }

  if (sample_rate == 16000) {
    *out_samples = std::move(mono);
    return true;
  }

  double ratio = 16000.0 / static_cast<double>(sample_rate);
  size_t out_len = std::max<size_t>(1, static_cast<size_t>(std::llround(mono.size() * ratio)));
  out_samples->resize(out_len);
  for (size_t i = 0; i < out_len; ++i) {
    double src_idx = static_cast<double>(i) / ratio;
    size_t i0 = std::min(static_cast<size_t>(src_idx), mono.size() - 1);
    size_t i1 = std::min(i0 + 1, mono.size() - 1);
    float frac = static_cast<float>(src_idx - static_cast<double>(i0));
    (*out_samples)[i] = mono[i0] * (1.0f - frac) + mono[i1] * frac;
  }
  return true;
}

const char *kAppCss = R"CSS(
window, .app-root, .modal-root {
  background-color: #0B1220;
  color: #F4F7FC;
  font-family: "Inter", "Noto Sans CJK SC", "Noto Sans CJK", "DejaVu Sans", sans-serif;
}

label {
  color: #F4F7FC;
  text-shadow: none;
}

.title-main {
  font-size: 19px;
  font-weight: 700;
  color: #F4F7FC;
}

.subtitle-main {
  font-size: 12px;
  color: #A2B2CC;
}

.cpu-locked {
  font-size: 11px;
  font-weight: 700;
  color: #F59E0B;
}

.version-pill {
  background-color: #11243E;
  border: 1px solid #1E3A5F;
  border-radius: 12px;
  padding: 2px 9px;
  color: #09D5EE;
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 11px;
  font-weight: 600;
}

.status-ready {
  background-color: #0D2E2A;
  border: 1px solid #10B981;
  border-radius: 14px;
  padding: 5px 12px;
  color: #34D399;
  font-size: 12px;
  font-weight: 700;
}

.status-missing {
  background-color: #2E2210;
  border: 1px solid #F59E0B;
  border-radius: 14px;
  padding: 5px 12px;
  color: #FBBF24;
  font-size: 12px;
  font-weight: 700;
}

.card {
  background-color: #131D30;
  border: 1px solid #24344F;
  border-radius: 11px;
  padding: 11px 13px;
}

.metric-card {
  background-color: #131D30;
  border: 1px solid #2B3D5E;
  border-radius: 11px;
  padding: 10px 11px;
}

.metric-title {
  font-size: 10.5px;
  font-weight: 700;
  color: #A2B2CC;
  letter-spacing: 0.3px;
}

.metric-value {
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 20px;
  font-weight: 700;
  color: #F8FAFC;
}

.metric-primary-cyan {
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 10px;
  font-weight: 600;
  color: #09D5EE;
}

.metric-primary-blue {
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 10px;
  font-weight: 600;
  color: #60A5FA;
}

.metric-primary-green {
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 10px;
  font-weight: 600;
  color: #34D399;
}

.metric-primary-violet {
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 10px;
  font-weight: 600;
  color: #A78BFA;
}

.metric-divider {
  background-color: #24344F;
  min-height: 1px;
  margin-top: 2px;
  margin-bottom: 2px;
}

.metric-sys {
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 9.5px;
  font-weight: 500;
  color: #8EA2C2;
}

.badge-cyan {
  background-color: #0E293D;
  border-radius: 9px;
  padding: 1px 6px;
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 9.5px;
  font-weight: 700;
  color: #09D5EE;
}

.badge-blue {
  background-color: #13284C;
  border-radius: 9px;
  padding: 1px 6px;
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 9.5px;
  font-weight: 700;
  color: #60A5FA;
}

.badge-green {
  background-color: #0D2E2A;
  border-radius: 9px;
  padding: 1px 6px;
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 9.5px;
  font-weight: 700;
  color: #34D399;
}

.badge-violet {
  background-color: #221B44;
  border-radius: 9px;
  padding: 1px 6px;
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 9.5px;
  font-weight: 700;
  color: #A78BFA;
}

.dot-cyan { color: #09D5EE; font-size: 10px; }
.dot-blue { color: #3B82F6; font-size: 10px; }
.dot-green { color: #10B981; font-size: 10px; }
.dot-violet { color: #8B5CF6; font-size: 10px; }

.strip-mono {
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 11.5px;
  color: #9FB0CC;
}

.strip-vad {
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 11.5px;
  font-weight: 600;
  color: #09D5EE;
}

.source-pill {
  background-color: #0E293D;
  border: 1px solid #164E63;
  border-radius: 10px;
  padding: 2px 9px;
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 11px;
  color: #22D3EE;
}

button {
  background-image: none;
  background-color: #19263E;
  color: #F4F7FC;
  border: 1px solid #2B3D5E;
  border-radius: 8px;
  padding: 6px 13px;
  font-size: 12.5px;
  font-weight: 600;
  text-shadow: none;
  -gtk-icon-shadow: none;
  box-shadow: none;
}

button:hover {
  background-color: #213252;
  border-color: #3E5887;
}

button:disabled {
  opacity: 0.46;
  background-image: none;
  background-color: #131D30;
  color: #6E81A0;
  border-color: #1F2D46;
}

button.lang-active {
  background-image: linear-gradient(to right, #1D2554, #2B2467);
  border-color: #09D5EE;
  color: #FFFFFF;
}

button.lang-active:disabled {
  background-image: linear-gradient(to right, #182044, #221D52);
  border-color: #2E6478;
  color: #9FB0CC;
  opacity: 0.55;
}

button.mode-active {
  background-color: #0E2E47;
  border-color: #09D5EE;
  color: #22D3EE;
}

button.mode-active:disabled {
  background-color: #0C2336;
  border-color: #1C6B7D;
  color: #5FAAC0;
  opacity: 0.55;
}

button.thread-btn {
  padding: 5px 10px;
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 12px;
}

button.thread-active {
  background-color: #1D4ED8;
  border-color: #3B82F6;
  color: #FFFFFF;
}

button.thread-active:disabled {
  background-color: #17368A;
  border-color: #2B54A3;
  color: #A8BCE0;
  opacity: 0.52;
}

button.btn-primary {
  background-image: linear-gradient(to right, #38BDF8, #3B82F6);
  border-color: #60A5FA;
  color: #08101E;
  font-weight: 700;
  padding: 9px 14px;
}

button.btn-primary:hover {
  background-image: linear-gradient(to right, #67E8F9, #60A5FA);
  color: #08101E;
}

button.btn-primary:disabled {
  background-image: none;
  background-color: #1A2B45;
  border-color: #2A4266;
  color: #6E81A0;
}

button.btn-danger {
  background-image: none;
  background-color: #DC2626;
  border-color: #F87171;
  color: #FFFFFF;
  font-weight: 700;
  padding: 9px 14px;
}

button.btn-danger-soft {
  background-image: none;
  background-color: #2C151E;
  border-color: #7F1D1D;
  color: #F87171;
  font-weight: 600;
}

button.btn-action {
  background-color: #152238;
  border-color: #2B4266;
  color: #E2E8F0;
  padding: 9px 14px;
}

button.btn-cyan {
  background-color: #09D5EE;
  border-color: #22D3EE;
  color: #08101E;
  font-weight: 700;
}

button.btn-small {
  padding: 4px 10px;
  font-size: 11.5px;
}

textview, textview text {
  background-color: #131D30;
  color: #F8FAFC;
  font-family: "Inter", "Noto Sans CJK SC", "Noto Sans CJK", "DejaVu Sans", sans-serif;
  font-size: 16px;
}

entry {
  background-image: none;
  background-color: #0B1220;
  color: #F4F7FC;
  border: 1px solid #2B3D5E;
  border-radius: 7px;
  padding: 6px 10px;
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 12px;
}

.footer-text {
  font-size: 11.5px;
  color: #9FB0CC;
}

.channel-num {
  background-color: #09D5EE;
  color: #08101E;
  border-radius: 10px;
  padding: 1px 7px;
  font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
  font-size: 11px;
  font-weight: 700;
}
)CSS";

struct MetricCardWidgets {
  GtkWidget *lbl_title = nullptr;
  GtkWidget *lbl_badge = nullptr;
  GtkWidget *lbl_val = nullptr;
  GtkWidget *lbl_primary = nullptr;
  GtkWidget *lbl_sys = nullptr;
};

struct MemoryBreakdown {
  double asr_mb = 0.0;
  double ui_shell_mb = 0.0;
  double total_mb = 0.0;
  bool is_pss = true;
  bool is_loaded = false;
};

class OpenAsrGtkApp {
 public:
  explicit OpenAsrGtkApp(const CliOptions &cli) : cli_(cli), num_threads_(cli.threads) {
    if (num_threads_ != 1 && num_threads_ != 2 && num_threads_ != 4) {
      num_threads_ = 2;
    }
    ResolvePaths();
    MkdirRecursive(ModelDir(AsrLang::kZh));
    MkdirRecursive(ModelDir(AsrLang::kEn));

    telemetry_.sys_logical_cores = GetLinuxLogicalCores();
    ReadLinuxHostCpuTicks(&prev_host_busy_ticks_, &prev_host_total_ticks_);
    prev_monotonic_ns_ = MonotonicNs();
    prev_proc_cpu_ns_ = ProcessCpuTimeNs();
    double used_gb = 0.0, total_gb = 0.0;
    ReadLinuxSystemMemoryGb(&used_gb, &total_gb);
    telemetry_.sys_mem_used_gb = used_gb;
    telemetry_.sys_mem_total_gb = total_gb;
  }

  ~OpenAsrGtkApp() {
    if (sys_timer_id_ != 0) {
      g_source_remove(sys_timer_id_);
      sys_timer_id_ = 0;
    }
    StopLiveMic();
    TeardownEngine();
  }

  void BuildUi() {
    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, kAppCss, -1, nullptr);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);

    main_win_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(main_win_), "VoxNexus OpenASR");
    gtk_window_set_default_size(GTK_WINDOW(main_win_), 920, 660);
    gtk_widget_set_size_request(main_win_, 920, 660);
    gtk_style_context_add_class(gtk_widget_get_style_context(main_win_), "app-root");
    g_signal_connect(main_win_, "destroy", G_CALLBACK(+[](GtkWidget *, gpointer data) {
                       auto *self = static_cast<OpenAsrGtkApp *>(data);
                       self->shutting_down_.store(true);
                       if (self->sys_timer_id_ != 0) {
                         g_source_remove(self->sys_timer_id_);
                         self->sys_timer_id_ = 0;
                       }
                       self->StopLiveMic();
                       gtk_main_quit();
                     }),
                     this);

    GtkWidget *root_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 11);
    gtk_widget_set_margin_start(root_vbox, 18);
    gtk_widget_set_margin_end(root_vbox, 18);
    gtk_widget_set_margin_top(root_vbox, 16);
    gtk_widget_set_margin_bottom(root_vbox, 14);
    gtk_container_add(GTK_CONTAINER(main_win_), root_vbox);

    // 1. Header Bar
    GtkWidget *hdr_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_pack_start(GTK_BOX(root_vbox), hdr_box, FALSE, FALSE, 0);

    std::string logo_path = FindResource("voxnexus-logo-dark.png");
    if (!logo_path.empty()) {
      GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(logo_path.c_str(), -1, 30, TRUE, nullptr);
      if (pb) {
        GtkWidget *img = gtk_image_new_from_pixbuf(pb);
        gtk_box_pack_start(GTK_BOX(hdr_box), img, FALSE, FALSE, 0);
        g_object_unref(pb);
      }
    }

    GtkWidget *title_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *title_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *lbl_title = gtk_label_new("VoxNexus OpenASR");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_title), "title-main");
    std::string ver_txt = std::string("v") + kAppVersion + " \xC2\xB7 MNN " + kMnnVersion;
    GtkWidget *lbl_ver = gtk_label_new(ver_txt.c_str());
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_ver), "version-pill");
    gtk_box_pack_start(GTK_BOX(title_row), lbl_title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(title_row), lbl_ver, FALSE, FALSE, 0);

    GtkWidget *lbl_sub =
        gtk_label_new("100% On-Device Streaming & Offline ASR \xC2\xB7 Silero VAD");
    gtk_widget_set_halign(lbl_sub, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_sub), "subtitle-main");
    gtk_box_pack_start(GTK_BOX(title_vbox), title_row, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(title_vbox), lbl_sub, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hdr_box), title_vbox, FALSE, FALSE, 0);

    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(hdr_box), spacer, TRUE, TRUE, 0);

    lbl_model_badge_ = gtk_label_new("\xE2\x97\x8F Not Installed");
    gtk_widget_set_valign(lbl_model_badge_, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(hdr_box), lbl_model_badge_, FALSE, FALSE, 0);

    btn_models_ = gtk_button_new_with_label("Manage Models");
    gtk_widget_set_valign(btn_models_, GTK_ALIGN_CENTER);
    g_signal_connect(btn_models_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->ShowManageModelsDialog();
                     }),
                     this);
    gtk_box_pack_start(GTK_BOX(hdr_box), btn_models_, FALSE, FALSE, 0);

    GtkWidget *btn_legal = gtk_button_new_with_label("Licenses & Privacy");
    gtk_widget_set_valign(btn_legal, GTK_ALIGN_CENTER);
    g_signal_connect(btn_legal, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->ShowLicensesDialog();
                     }),
                     this);
    gtk_box_pack_start(GTK_BOX(hdr_box), btn_legal, FALSE, FALSE, 0);

    // 2. Controls Card
    GtkWidget *ctrl_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(ctrl_card), "card");
    gtk_box_pack_start(GTK_BOX(root_vbox), ctrl_card, FALSE, FALSE, 0);

    GtkWidget *lang_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_set_homogeneous(GTK_BOX(lang_row), TRUE);
    btn_lang_zh_ = gtk_button_new_with_label("\xE2\x97\x8F  Chinese (ZH-28M)");
    btn_lang_en_ = gtk_button_new_with_label("\xE2\x97\x8F  English (EN-24M)");
    g_signal_connect(btn_lang_zh_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->SelectLanguage(AsrLang::kZh);
                     }),
                     this);
    g_signal_connect(btn_lang_en_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->SelectLanguage(AsrLang::kEn);
                     }),
                     this);
    gtk_box_pack_start(GTK_BOX(lang_row), btn_lang_zh_, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(lang_row), btn_lang_en_, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(ctrl_card), lang_row, FALSE, FALSE, 0);

    GtkWidget *mode_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *mode_pair = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_set_homogeneous(GTK_BOX(mode_pair), TRUE);
    btn_mode_stream_ = gtk_button_new_with_label("Streaming (60 ms)");
    btn_mode_offline_ = gtk_button_new_with_label("Offline File");
    g_signal_connect(btn_mode_stream_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->SelectMode(AsrMode::kStreaming);
                     }),
                     this);
    g_signal_connect(btn_mode_offline_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->SelectMode(AsrMode::kOffline);
                     }),
                     this);
    gtk_box_pack_start(GTK_BOX(mode_pair), btn_mode_stream_, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(mode_pair), btn_mode_offline_, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(mode_row), mode_pair, TRUE, TRUE, 0);

    lbl_cpu_caption_ = gtk_label_new("CPU:");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_cpu_caption_), "subtitle-main");
    gtk_box_pack_start(GTK_BOX(mode_row), lbl_cpu_caption_, FALSE, FALSE, 2);

    const int thread_vals[3] = {1, 2, 4};
    for (int i = 0; i < 3; ++i) {
      std::string t_lbl = std::to_string(thread_vals[i]) + "T";
      btn_threads_[i] = gtk_button_new_with_label(t_lbl.c_str());
      gtk_style_context_add_class(gtk_widget_get_style_context(btn_threads_[i]), "thread-btn");
      g_object_set_data(G_OBJECT(btn_threads_[i]), "threads", GINT_TO_POINTER(thread_vals[i]));
      g_signal_connect(btn_threads_[i], "clicked", G_CALLBACK(+[](GtkButton *b, gpointer d) {
                         int t = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "threads"));
                         static_cast<OpenAsrGtkApp *>(d)->SelectThreads(t);
                       }),
                       this);
      gtk_box_pack_start(GTK_BOX(mode_row), btn_threads_[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(ctrl_card), mode_row, FALSE, FALSE, 0);

    // 3. Action Bar Card
    GtkWidget *act_card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_set_homogeneous(GTK_BOX(act_card), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(act_card), "card");
    gtk_box_pack_start(GTK_BOX(root_vbox), act_card, FALSE, FALSE, 0);

    btn_live_mic_ = gtk_button_new_with_label("Start Live Mic");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_live_mic_), "btn-primary");
    g_signal_connect(btn_live_mic_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->ToggleLiveMic();
                     }),
                     this);

    btn_sample_ = gtk_button_new_with_label("Sample (4.0s)");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_sample_), "btn-action");
    g_signal_connect(btn_sample_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->RunBundledSampleAsync();
                     }),
                     this);

    btn_wav_ = gtk_button_new_with_label("Stream WAV...");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_wav_), "btn-action");
    g_signal_connect(btn_wav_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->PickAndRunWavFile();
                     }),
                     this);

    gtk_box_pack_start(GTK_BOX(act_card), btn_live_mic_, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(act_card), btn_sample_, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(act_card), btn_wav_, TRUE, TRUE, 0);

    // 4. 4-Metric Isolated ASR vs System Load Telemetry HUD (Matches macOS dc2bb75)
    GtkWidget *hud_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_set_homogeneous(GTK_BOX(hud_row), TRUE);
    gtk_box_pack_start(GTK_BOX(root_vbox), hud_row, FALSE, FALSE, 0);

    CreateMetricCard(hud_row, "RTF", "badge-cyan", "dot-cyan", "metric-primary-cyan",
                     &card_rtf_);
    CreateMetricCard(hud_row, "FIRST TOKEN (TTFT)", "badge-blue", "dot-blue",
                     "metric-primary-blue", &card_lat_);
    CreateMetricCard(hud_row, "ASR MEMORY", "badge-green", "dot-green",
                     "metric-primary-green", &card_mem_);
    CreateMetricCard(hud_row, "ASR CPU LOAD", "badge-violet", "dot-violet",
                     "metric-primary-violet", &card_cpu_);

    // 5. Transcript Output Card
    GtkWidget *tx_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_style_context_add_class(gtk_widget_get_style_context(tx_card), "card");
    gtk_box_pack_start(GTK_BOX(root_vbox), tx_card, TRUE, TRUE, 0);

    GtkWidget *tx_hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *lbl_tx_title = gtk_label_new("TRANSCRIPT OUTPUT");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_tx_title), "metric-title");
    lbl_tx_source_ = gtk_label_new("Idle");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_tx_source_), "source-pill");
    gtk_box_pack_start(GTK_BOX(tx_hdr), lbl_tx_title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tx_hdr), lbl_tx_source_, FALSE, FALSE, 0);
    GtkWidget *tx_sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(tx_hdr), tx_sp, TRUE, TRUE, 0);

    GtkWidget *btn_copy = gtk_button_new_with_label("Copy");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_copy), "btn-small");
    g_signal_connect(btn_copy, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->CopyTranscript();
                     }),
                     this);

    GtkWidget *btn_clear = gtk_button_new_with_label("Clear");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_clear), "btn-small");
    g_signal_connect(btn_clear, "clicked", G_CALLBACK(+[](GtkButton *, gpointer d) {
                       static_cast<OpenAsrGtkApp *>(d)->ClearTranscript();
                     }),
                     this);

    gtk_box_pack_start(GTK_BOX(tx_hdr), btn_copy, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tx_hdr), btn_clear, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tx_card), tx_hdr, FALSE, FALSE, 0);

    GtkWidget *scroll = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    txt_view_ = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(txt_view_), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(txt_view_), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(txt_view_), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(txt_view_), 6);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(txt_view_), 6);
    gtk_container_add(GTK_CONTAINER(scroll), txt_view_);
    gtk_box_pack_start(GTK_BOX(tx_card), scroll, TRUE, TRUE, 0);

    // 6. Footer Status Strip
    GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    lbl_footer_left_ = gtk_label_new("\xE2\x97\x8F Ready for local inference");
    gtk_label_set_ellipsize(GTK_LABEL(lbl_footer_left_), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_footer_left_), "footer-text");
    GtkWidget *lbl_footer_right = gtk_label_new("100% Local \xC2\xB7 Zero Cloud Upload");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_footer_right), "footer-text");
    gtk_box_pack_start(GTK_BOX(footer), lbl_footer_left_, TRUE, TRUE, 0);
    gtk_widget_set_halign(lbl_footer_left_, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(footer), lbl_footer_right, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root_vbox), footer, FALSE, FALSE, 0);

    gtk_widget_show_all(main_win_);
    gtk_window_move(GTK_WINDOW(main_win_), 40, 30);

    // Record GTK3 UI shell baseline after initial widget realization (before model load)
    bool is_pss = true;
    RecordUiBaselineIfUnloaded(ReadLinuxMemoryMb(&is_pss));
    RefreshSystemMemorySnapshot();
    RefreshUiControls();
    SetTranscriptPlaceholder();

    sys_timer_id_ = g_timeout_add(1000, +[](gpointer d) -> gboolean {
      auto *self = static_cast<OpenAsrGtkApp *>(d);
      if (self->shutting_down_.load()) return G_SOURCE_REMOVE;
      self->PollSystemTelemetryTick();
      return G_SOURCE_CONTINUE;
    }, this);

    bool has_cli_automation =
        !cli_.import_zip_zh.empty() || !cli_.import_zip_en.empty() ||
        !cli_.autorun.empty() || !cli_.screenshot_main.empty() ||
        !cli_.screenshot_models.empty();
    if (has_cli_automation) {
      g_timeout_add(200, +[](gpointer d) -> gboolean {
        static_cast<OpenAsrGtkApp *>(d)->RunCliAutomation();
        return G_SOURCE_REMOVE;
      }, this);
    } else {
      g_timeout_add(150, +[](gpointer d) -> gboolean {
        auto *self = static_cast<OpenAsrGtkApp *>(d);
        if (!self->shutting_down_.load()) {
          bool pss = true;
          self->RecordUiBaselineIfUnloaded(ReadLinuxMemoryMb(&pss));
          self->PreloadActiveModelAsync();
        }
        return G_SOURCE_REMOVE;
      }, this);
    }
  }

  int exit_code() const { return exit_code_; }

 private:
  static void CreateMetricCard(GtkWidget *parent,
                               const char *title,
                               const char *badge_cls,
                               const char *dot_cls,
                               const char *primary_cls,
                               MetricCardWidgets *out) {
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(card), "metric-card");

    GtkWidget *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    out->lbl_title = gtk_label_new(title);
    gtk_style_context_add_class(gtk_widget_get_style_context(out->lbl_title), "metric-title");
    gtk_label_set_ellipsize(GTK_LABEL(out->lbl_title), PANGO_ELLIPSIZE_END);

    out->lbl_badge = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(out->lbl_badge), badge_cls);
    gtk_widget_set_no_show_all(out->lbl_badge, TRUE);

    GtkWidget *dot = gtk_label_new("\xE2\x97\x8F");
    gtk_style_context_add_class(gtk_widget_get_style_context(dot), dot_cls);

    gtk_box_pack_start(GTK_BOX(top), out->lbl_title, FALSE, FALSE, 0);
    GtkWidget *sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(top), sp, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(top), out->lbl_badge, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top), dot, FALSE, FALSE, 0);

    out->lbl_val = gtk_label_new("0.0000");
    gtk_widget_set_halign(out->lbl_val, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(out->lbl_val), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(out->lbl_val), "metric-value");

    out->lbl_primary = gtk_label_new("");
    gtk_widget_set_halign(out->lbl_primary, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(out->lbl_primary), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(out->lbl_primary), primary_cls);

    GtkWidget *sep = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(sep), "metric-divider");

    out->lbl_sys = gtk_label_new("");
    gtk_widget_set_halign(out->lbl_sys, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(out->lbl_sys), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(out->lbl_sys), "metric-sys");

    gtk_box_pack_start(GTK_BOX(card), top, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(card), out->lbl_val, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(card), out->lbl_primary, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(card), sep, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(card), out->lbl_sys, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(parent), card, TRUE, TRUE, 0);
  }

  bool IsConfigLocked() const {
    return mic_running_.load() || busy_.load();
  }

  GtkWindow *ActiveTransientParent() const {
    if (models_win_ && gtk_widget_get_visible(models_win_)) {
      return GTK_WINDOW(models_win_);
    }
    return GTK_WINDOW(main_win_);
  }

  void RecordUiBaselineIfUnloaded(double proc_mb) {
    if (proc_mb <= 0.0 || engine_loaded_.load()) return;
    double cur = ui_shell_mb_.load();
    if (cur <= 0.0 || proc_mb < cur) {
      ui_shell_mb_.store(proc_mb);
    }
  }

  MemoryBreakdown CurrentMemoryBreakdown() const {
    bool is_pss = true;
    double total = ReadLinuxMemoryMb(&is_pss);
    double base = ui_shell_mb_.load();
    if (!engine_loaded_.load()) {
      double shell = (base > 0.0) ? std::min(base, total) : total;
      return {0.0, shell, total, is_pss, false};
    }
    double shell = (base > 0.0) ? std::min(base, total) : 0.0;
    double asr = std::max(0.0, total - shell);
    return {asr, shell, total, is_pss, true};
  }

  void RefreshSystemMemorySnapshot() {
    MemoryBreakdown mem = CurrentMemoryBreakdown();
    double used_gb = 0.0, total_gb = 0.0;
    ReadLinuxSystemMemoryGb(&used_gb, &total_gb);
    telemetry_.asr_mem_current_mb = mem.asr_mb;
    telemetry_.ui_shell_mb = mem.ui_shell_mb;
    telemetry_.total_proc_mb = mem.total_mb;
    telemetry_.mem_is_pss = mem.is_pss;
    telemetry_.sys_mem_used_gb = std::max(0.0, used_gb - mem.asr_mb / 1024.0);
    telemetry_.sys_mem_total_gb = total_gb;
    telemetry_.sys_logical_cores = GetLinuxLogicalCores();
  }

  void PollSystemTelemetryTick() {
    const double n_cores = static_cast<double>(std::max(1, GetLinuxLogicalCores()));
    uint64_t hb = 0, ht = 0;
    ReadLinuxHostCpuTicks(&hb, &ht);
    uint64_t now_w = MonotonicNs();
    uint64_t now_p = ProcessCpuTimeNs();

    double proc_all_pct = 0.0;
    if (now_w > prev_monotonic_ns_) {
      double dt_w = static_cast<double>(now_w - prev_monotonic_ns_);
      double dt_p = static_cast<double>(now_p >= prev_proc_cpu_ns_ ? (now_p - prev_proc_cpu_ns_) : 0ULL);
      proc_all_pct = std::min(100.0, std::max(0.0, (dt_p / (dt_w * n_cores)) * 100.0));
    }
    if (ht > prev_host_total_ticks_) {
      double db = static_cast<double>(hb >= prev_host_busy_ticks_ ? (hb - prev_host_busy_ticks_) : 0ULL);
      double dt = static_cast<double>(ht - prev_host_total_ticks_);
      double host_total_pct = std::min(100.0, std::max(0.0, (db / dt) * 100.0));
      latest_sys_cpu_other_pct_ = std::max(0.0, host_total_pct - proc_all_pct);
    }
    prev_host_busy_ticks_ = hb;
    prev_host_total_ticks_ = ht;
    prev_monotonic_ns_ = now_w;
    prev_proc_cpu_ns_ = now_p;

    telemetry_.sys_cpu_other_pct = latest_sys_cpu_other_pct_;
    RefreshSystemMemorySnapshot();
    if (!mic_running_.load() && !busy_.load()) {
      telemetry_.asr_cpu_current_pct = 0.0;
    }
    RefreshTelemetryHud();
  }

  void ResetRunTelemetryForConfigChange() {
    telemetry_.first_token_ms = 0.0;
    telemetry_.decode_ms = 0.0;
    telemetry_.audio_sec = 0.0;
    telemetry_.rtf = 0.0;
    telemetry_.asr_cpu_current_pct = 0.0;
    telemetry_.asr_cpu_avg_pct = 0.0;
    telemetry_.asr_cpu_peak_pct = 0.0;
    telemetry_.cpu_percent = 0.0;
    telemetry_.asr_mem_avg_mb = 0.0;
    telemetry_.asr_mem_peak_mb = 0.0;
    telemetry_.vad_segments = 0;
    telemetry_.has_run = false;
    telemetry_.last_run_was_file = false;
    if (lbl_tx_source_) {
      gtk_label_set_text(GTK_LABEL(lbl_tx_source_), "Idle");
    }
    RefreshSystemMemorySnapshot();
  }

  void PreloadActiveModelAsync() {
    if (IsConfigLocked()) return;
    ModelStatus st = QueryModelStatus(selected_lang_);
    if (!st.installed) {
      RefreshSystemMemorySnapshot();
      RefreshUiControls();
      return;
    }
    AsrLang lang = selected_lang_;
    int threads = num_threads_;
    std::thread([this, lang, threads]() {
      std::string err;
      bool ok = EnsureEngineLoaded(lang, threads, &err);
      double load_ms = last_cold_load_ms_;
      PostToMain([this, ok, lang, threads, load_ms, err]() {
        if (shutting_down_.load()) return;
        if (ok) {
          telemetry_.cold_load_ms = load_ms;
          RefreshSystemMemorySnapshot();
          RefreshTelemetryHud();
          if (!IsConfigLocked()) {
            char msg[160];
            snprintf(msg, sizeof(msg), "Loaded %s (%dT) in %.1f ms.",
                     lang == AsrLang::kZh ? "VoxNexus-ASR-zh-28M-v1" : "VoxNexus-ASR-en-24M-v1",
                     threads, load_ms);
            SetFooterStatus(msg, true);
          }
        } else if (!err.empty()) {
          SetFooterStatus(err, false);
        }
      });
    }).detach();
  }

  void ResolvePaths() {
    char exe_buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe_buf, sizeof(exe_buf) - 1);
    if (n > 0) {
      exe_buf[n] = '\0';
      exe_dir_ = DirName(std::string(exe_buf));
    } else {
      exe_dir_ = ".";
    }

    const char *env_res = getenv("VOXNEXUS_RESOURCE_DIR");
    if (env_res && env_res[0] != '\0') {
      resource_dirs_.push_back(env_res);
    }
    resource_dirs_.push_back(exe_dir_ + "/../share/voxnexus-openasr");
    resource_dirs_.push_back(exe_dir_ + "/share/voxnexus-openasr");
    resource_dirs_.push_back(exe_dir_ + "/../../macos/VoxNexusOpenASR/Resources");
    resource_dirs_.push_back(exe_dir_ + "/../macos/VoxNexusOpenASR/Resources");

    const char *env_models = getenv("VOXNEXUS_MODEL_ROOT");
    if (env_models && env_models[0] != '\0') {
      model_root_ = env_models;
    } else {
      const char *xdg = getenv("XDG_DATA_HOME");
      if (xdg && xdg[0] != '\0') {
        model_root_ = std::string(xdg) + "/voxnexus-openasr/models";
      } else {
        const char *home = getenv("HOME");
        model_root_ = std::string(home ? home : "/tmp") + "/.local/share/voxnexus-openasr/models";
      }
    }
  }

  std::string FindResource(const std::string &rel) const {
    const std::vector<std::string> candidates = {
        rel,
        "vad/" + rel,
        "samples/" + rel,
        "licenses/" + rel,
    };
    for (const auto &base : resource_dirs_) {
      for (const auto &c : candidates) {
        std::string full = base + "/" + c;
        if (FileExists(full)) return full;
      }
    }
    return "";
  }

  std::string ModelDir(AsrLang lang) const {
    return model_root_ + (lang == AsrLang::kZh ? "/zh" : "/en");
  }

  ModelStatus QueryModelStatus(AsrLang lang) const {
    ModelStatus st;
    st.dir_path = ModelDir(lang);
    const char *core[4] = {"encoder.mnn", "decoder.mnn", "joiner.mnn", "tokens.txt"};
    bool all_ok = true;
    int64_t sum = 0;
    for (const char *f : core) {
      std::string p = st.dir_path + "/" + f;
      if (!FileExists(p)) {
        all_ok = false;
      } else {
        sum += FileSize(p);
      }
    }
    st.installed = all_ok;
    st.has_license = FileExists(st.dir_path + "/LICENSE");
    st.has_notice = FileExists(st.dir_path + "/NOTICE");
    if (st.has_license) sum += FileSize(st.dir_path + "/LICENSE");
    if (st.has_notice) sum += FileSize(st.dir_path + "/NOTICE");
    st.total_bytes = sum;
    return st;
  }

  void EnsureCompanionLegalFiles(AsrLang lang) {
    std::string dir = ModelDir(lang);
    MkdirRecursive(dir);
    std::string lic_dst = dir + "/LICENSE";
    if (!FileExists(lic_dst)) {
      std::string src = FindResource("MODEL_LICENSE_DEFAULT.txt");
      if (!src.empty()) CopyFileBinary(src, lic_dst);
    }
    std::string not_dst = dir + "/NOTICE";
    if (!FileExists(not_dst)) {
      std::string src =
          FindResource(lang == AsrLang::kZh ? "MODEL_NOTICE_ZH.txt" : "MODEL_NOTICE_EN.txt");
      if (!src.empty()) CopyFileBinary(src, not_dst);
    }
  }

  static std::string CanonicalModelFilename(const std::string &name) {
    std::string lower = ToLowerAscii(name);
    if (lower.size() >= 4 && lower.rfind(".mnn") == lower.size() - 4) {
      if (lower.find("encoder") == 0) return "encoder.mnn";
      if (lower.find("decoder") == 0) return "decoder.mnn";
      if (lower.find("joiner") == 0) return "joiner.mnn";
    }
    if (lower.size() >= 4 && lower.rfind(".txt") == lower.size() - 4) {
      if (lower.find("tokens") == 0) return "tokens.txt";
    }
    if (lower == "license" || lower == "license.txt") return "LICENSE";
    if (lower == "notice" || lower == "notice.txt") return "NOTICE";
    return "";
  }

  bool ImportZipForLang(AsrLang lang, const std::string &zip_path, std::string *msg) {
    if (IsConfigLocked()) {
      if (msg) *msg = "Stop recording or wait for transcription to finish before modifying models.";
      return false;
    }
    std::string dst = ModelDir(lang);
    MkdirRecursive(dst);
    char err_buf[512];
    int n = vn_extract_zip_archive(zip_path.c_str(), dst.c_str(), err_buf, sizeof(err_buf));
    if (n < 0) {
      if (msg) *msg = std::string("ZIP extraction failed: ") + err_buf;
      return false;
    }
    EnsureCompanionLegalFiles(lang);
    ModelStatus st = QueryModelStatus(lang);
    if (!st.installed) {
      if (msg) *msg = "Archive extracted, but encoder.mnn/decoder.mnn/joiner.mnn/tokens.txt are incomplete.";
      return false;
    }
    if (loaded_lang_ == lang) {
      TeardownEngine();
    }
    if (msg) {
      std::ostringstream oss;
      oss << "Installed " << (lang == AsrLang::kZh ? "ZH-28M" : "EN-24M")
          << " (" << std::fixed << std::setprecision(1)
          << (static_cast<double>(st.total_bytes) / (1024.0 * 1024.0)) << " MB)";
      *msg = oss.str();
    }
    return true;
  }

  bool ImportFolderForLang(AsrLang lang, const std::string &src_dir, std::string *msg) {
    if (IsConfigLocked()) {
      if (msg) *msg = "Stop recording or wait for transcription to finish before modifying models.";
      return false;
    }
    DIR *d = opendir(src_dir.c_str());
    if (!d) {
      if (msg) *msg = "Cannot open selected directory: " + src_dir;
      return false;
    }
    std::string dst = ModelDir(lang);
    MkdirRecursive(dst);
    struct dirent *ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
      std::string name = ent->d_name;
      if (name == "." || name == "..") continue;
      std::string target = CanonicalModelFilename(name);
      if (!target.empty()) {
        CopyFileBinary(src_dir + "/" + name, dst + "/" + target);
      }
    }
    closedir(d);
    ModelStatus st = QueryModelStatus(lang);
    if (!st.installed) {
      if (msg) *msg = "Selected folder is missing required encoder/decoder/joiner .mnn or tokens.txt files.";
      return false;
    }
    EnsureCompanionLegalFiles(lang);
    st = QueryModelStatus(lang);
    if (loaded_lang_ == lang) TeardownEngine();
    if (msg) *msg = "Imported model folder into " + dst;
    return true;
  }

  void ScanSingleDropSubdir(AsrLang lang) {
    std::string dir = ModelDir(lang);
    MkdirRecursive(dir);
    DIR *d = opendir(dir.c_str());
    if (!d) return;
    std::vector<std::string> zips;
    struct dirent *ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
      std::string name = ent->d_name;
      if (name == "." || name == "..") continue;
      std::string lower = ToLowerAscii(name);
      if (lower.size() > 4 && lower.rfind(".zip") == lower.size() - 4 && lower[0] != '.') {
        zips.push_back(dir + "/" + name);
        continue;
      }
      std::string canon = CanonicalModelFilename(name);
      if (!canon.empty() && canon != name) {
        CopyFileBinary(dir + "/" + name, dir + "/" + canon);
      }
    }
    closedir(d);
    for (const auto &zp : zips) {
      char err_buf[256];
      vn_extract_zip_archive(zp.c_str(), dir.c_str(), err_buf, sizeof(err_buf));
    }
    if (QueryModelStatus(lang).installed) {
      EnsureCompanionLegalFiles(lang);
    }
  }

  void ScanLocalDropFolders(std::string *out_msg) {
    if (IsConfigLocked()) {
      if (out_msg) *out_msg = "Cannot scan/reload models while inference is active.";
      return;
    }
    MkdirRecursive(model_root_);
    DIR *root_d = opendir(model_root_.c_str());
    if (root_d) {
      struct dirent *ent = nullptr;
      while ((ent = readdir(root_d)) != nullptr) {
        std::string name = ent->d_name;
        std::string lower = ToLowerAscii(name);
        if (lower.size() > 4 && lower.rfind(".zip") == lower.size() - 4 && lower[0] != '.') {
          std::string full = model_root_ + "/" + name;
          char err_buf[256];
          if (lower.find("zh") != std::string::npos) {
            vn_extract_zip_archive(full.c_str(), ModelDir(AsrLang::kZh).c_str(), err_buf, sizeof(err_buf));
          } else if (lower.find("en") != std::string::npos) {
            vn_extract_zip_archive(full.c_str(), ModelDir(AsrLang::kEn).c_str(), err_buf, sizeof(err_buf));
          }
        }
      }
      closedir(root_d);
    }
    ScanSingleDropSubdir(AsrLang::kZh);
    ScanSingleDropSubdir(AsrLang::kEn);

    ModelStatus z = QueryModelStatus(AsrLang::kZh);
    ModelStatus e = QueryModelStatus(AsrLang::kEn);
    if (out_msg) {
      std::ostringstream oss;
      oss << "Scanned " << model_root_ << " \xC2\xB7 ZH: "
          << (z.installed ? "Ready" : "Missing")
          << " \xC2\xB7 EN: " << (e.installed ? "Ready" : "Missing");
      *out_msg = oss.str();
    }
    if (QueryModelStatus(selected_lang_).installed) {
      PreloadActiveModelAsync();
    }
  }

  bool ClearInstalledModels(std::string *out_msg) {
    if (IsConfigLocked()) {
      if (out_msg) *out_msg = "Stop recording or wait for transcription to complete before clearing models.";
      return false;
    }
    TeardownEngine();
    const AsrLang langs[2] = {AsrLang::kZh, AsrLang::kEn};
    const char *files[6] = {"encoder.mnn", "decoder.mnn", "joiner.mnn", "tokens.txt", "LICENSE", "NOTICE"};
    for (AsrLang l : langs) {
      std::string dir = ModelDir(l);
      for (const char *f : files) {
        unlink((dir + "/" + f).c_str());
      }
    }
    ResetRunTelemetryForConfigChange();
    telemetry_.cold_load_ms = 0.0;
    SetTranscriptPlaceholder();
    RefreshUiControls();
    if (out_msg) {
      *out_msg = "Cleared installed ASR weights from " + model_root_ + "/{zh,en}.";
    }
    SetFooterStatus("Cleared local ASR model weights.", true);
    return true;
  }

  bool DownloadWithHfToken(AsrLang lang, const std::string &raw_token, std::string *msg) {
    if (IsConfigLocked()) {
      if (msg) *msg = "Stop recording or wait for transcription to finish before downloading models.";
      return false;
    }
    std::string token = TrimString(raw_token);
    if (token.empty()) {
      const char *env_tok = getenv("HF_TOKEN");
      if (env_tok) token = TrimString(env_tok);
    }
    if (token.empty()) {
      if (msg) {
        *msg = "Enter a Read-scoped Hugging Face token (hf_...) after unlocking gated access at "
               "https://huggingface.co/voxnexusai.";
      }
      return false;
    }

    std::string dst_dir = ModelDir(lang);
    MkdirRecursive(dst_dir);
    std::string tmp_zip = dst_dir + "/.download_bundle.zip";
    const char *url = (lang == AsrLang::kZh) ? kHfZhZipUrl : kHfEnZipUrl;

    int cfg_pipe[2] = {-1, -1};
    int out_pipe[2] = {-1, -1};
    if (pipe(cfg_pipe) != 0 || pipe(out_pipe) != 0) {
      if (cfg_pipe[0] >= 0) { close(cfg_pipe[0]); close(cfg_pipe[1]); }
      if (msg) *msg = "Failed creating OS pipe for curl.";
      return false;
    }

    pid_t pid = fork();
    if (pid == 0) {
      dup2(cfg_pipe[0], STDIN_FILENO);
      dup2(out_pipe[1], STDOUT_FILENO);
      close(cfg_pipe[0]);
      close(cfg_pipe[1]);
      close(out_pipe[0]);
      close(out_pipe[1]);
      execlp("curl", "curl", "-sS", "-L", "--config", "-", "-o", tmp_zip.c_str(),
             "-w", "%{http_code}", url, static_cast<char *>(nullptr));
      _exit(127);
    }
    close(cfg_pipe[0]);
    close(out_pipe[1]);

    std::string hdr_line = "header = \"Authorization: Bearer " + token + "\"\n";
    ssize_t wr = write(cfg_pipe[1], hdr_line.data(), hdr_line.size());
    (void)wr;
    close(cfg_pipe[1]);

    char code_buf[64] = {0};
    ssize_t rn = read(out_pipe[0], code_buf, sizeof(code_buf) - 1);
    if (rn > 0) code_buf[rn] = '\0';
    close(out_pipe[0]);

    int wstatus = 0;
    waitpid(pid, &wstatus, 0);
    int http_code = atoi(code_buf);

    if (http_code == 401 || http_code == 403) {
      unlink(tmp_zip.c_str());
      if (msg) {
        std::ostringstream oss;
        oss << "HTTP " << http_code << " (Gated Repository): Unlock free evaluation access at "
            << (lang == AsrLang::kZh ? kHfZhRepoUrl : kHfEnRepoUrl)
            << " and register commercial deployments at " << kCommercialUrl << ".";
        *msg = oss.str();
      }
      return false;
    }

    if (!WIFEXITED(wstatus) || WEXITSTATUS(wstatus) != 0 || http_code != 200) {
      unlink(tmp_zip.c_str());
      if (msg) {
        std::ostringstream oss;
        oss << "Download failed (HTTP " << http_code << "). Verify network or curl installation.";
        *msg = oss.str();
      }
      return false;
    }

    bool ok = ImportZipForLang(lang, tmp_zip, msg);
    unlink(tmp_zip.c_str());
    return ok;
  }

  // Engine Lifecycle
  bool EnsureEngineLoaded(AsrLang lang, int threads, std::string *err) {
    std::lock_guard<std::mutex> lk(engine_mu_);
    ModelStatus st = QueryModelStatus(lang);
    if (!st.installed) {
      if (err) {
        *err = std::string("Model not installed for ") +
               (lang == AsrLang::kZh ? "Chinese (ZH-28M)" : "English (EN-24M)") +
               ". Click 'Manage Models' to import the .zip bundle.";
      }
      return false;
    }

    if (recognizer_ && loaded_lang_ == lang && loaded_threads_ == threads &&
        loaded_dir_ == st.dir_path) {
      return true;
    }

    const bool was_unloaded = (recognizer_ == nullptr);
    TeardownEngineLocked();
    if (was_unloaded && ui_shell_mb_.load() <= 0.0) {
      bool is_pss = true;
      ui_shell_mb_.store(ReadLinuxMemoryMb(&is_pss));
    }

    std::string enc = st.dir_path + "/encoder.mnn";
    std::string dec = st.dir_path + "/decoder.mnn";
    std::string joi = st.dir_path + "/joiner.mnn";
    std::string tok = st.dir_path + "/tokens.txt";
    vad_path_ = FindResource("silero_vad.mnn");

    // Pre-size MNN 3.6.2 singleton ThreadPool to >= 4 threads once per process
    // AFTER ui_shell_mb_ is locked in, so interactive 2T -> 4T switching scales cleanly.
    if (!mnn_pool_warmed_ && !vad_path_.empty()) {
      SherpaMnnVadModelConfig warm_vcfg;
      memset(&warm_vcfg, 0, sizeof(warm_vcfg));
      warm_vcfg.silero_vad.model = vad_path_.c_str();
      warm_vcfg.silero_vad.threshold = 0.5f;
      warm_vcfg.silero_vad.min_silence_duration = 0.25f;
      warm_vcfg.silero_vad.min_speech_duration = 0.15f;
      warm_vcfg.silero_vad.window_size = 512;
      warm_vcfg.silero_vad.max_speech_duration = 20.0f;
      warm_vcfg.sample_rate = 16000;
      warm_vcfg.num_threads = std::max(threads, 4);
      warm_vcfg.provider = "cpu";
      warm_vcfg.debug = 0;
      const SherpaMnnVoiceActivityDetector *warm_vad =
          SherpaMnnCreateVoiceActivityDetector(&warm_vcfg, 1.0f);
      if (warm_vad) {
        SherpaMnnDestroyVoiceActivityDetector(warm_vad);
      }
      mnn_pool_warmed_ = true;
    }

    float penalty = vn_infer_blank_penalty(tok.c_str());
    if (penalty <= 0.0f && lang == AsrLang::kZh) {
      penalty = 0.6f;
    }

    SherpaMnnOnlineRecognizerConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.feat_config.sample_rate = 16000;
    cfg.feat_config.feature_dim = 80;
    cfg.model_config.transducer.encoder = enc.c_str();
    cfg.model_config.transducer.decoder = dec.c_str();
    cfg.model_config.transducer.joiner = joi.c_str();
    cfg.model_config.tokens = tok.c_str();
    cfg.model_config.num_threads = threads;
    cfg.model_config.provider = "cpu";
    cfg.model_config.debug = 0;
    cfg.model_config.model_type = "zipformer2";
    cfg.decoding_method = "modified_beam_search";
    cfg.max_active_paths = 4;
    cfg.blank_penalty = penalty;
    cfg.enable_endpoint = 1;
    cfg.rule1_min_trailing_silence = 2.0f;
    cfg.rule2_min_trailing_silence = 1.0f;
    cfg.rule3_min_utterance_length = 20.0f;

    double t0 = MonotonicMs();
    recognizer_ = SherpaMnnCreateOnlineRecognizer(&cfg);
    last_cold_load_ms_ = MonotonicMs() - t0;

    if (!recognizer_) {
      if (err) *err = "SherpaMnnCreateOnlineRecognizer failed for " + st.dir_path;
      return false;
    }

    if (!vad_path_.empty()) {
      stream_vad_ = CreateSileroVad(vad_path_);
    }

    loaded_lang_ = lang;
    loaded_threads_ = threads;
    loaded_dir_ = st.dir_path;
    engine_loaded_.store(true);
    return true;
  }

  static const SherpaMnnVoiceActivityDetector *CreateSileroVad(const std::string &path) {
    if (path.empty()) return nullptr;
    SherpaMnnVadModelConfig vcfg;
    memset(&vcfg, 0, sizeof(vcfg));
    vcfg.silero_vad.model = path.c_str();
    vcfg.silero_vad.threshold = 0.35f;
    vcfg.silero_vad.min_silence_duration = 0.25f;
    vcfg.silero_vad.min_speech_duration = 0.10f;
    vcfg.silero_vad.window_size = 512;
    vcfg.silero_vad.max_speech_duration = 20.0f;
    vcfg.sample_rate = 16000;
    vcfg.num_threads = 1;
    vcfg.provider = "cpu";
    vcfg.debug = 0;
    return SherpaMnnCreateVoiceActivityDetector(&vcfg, 60.0f);
  }

  static std::string ReadStreamText(const SherpaMnnOnlineRecognizer *rec,
                                    const SherpaMnnOnlineStream *stream) {
    const SherpaMnnOnlineRecognizerResult *res = SherpaMnnGetOnlineStreamResult(rec, stream);
    if (!res) return "";
    std::string txt = res->text ? TrimString(res->text) : "";
    SherpaMnnDestroyOnlineRecognizerResult(res);
    return txt;
  }

  static std::string JoinUtterances(const std::vector<std::string> &parts, AsrLang lang) {
    const char *sep = (lang == AsrLang::kZh) ? "" : " ";
    std::ostringstream oss;
    for (size_t i = 0; i < parts.size(); ++i) {
      if (i > 0) oss << sep;
      oss << parts[i];
    }
    return oss.str();
  }

  void TeardownEngine() {
    std::lock_guard<std::mutex> lk(engine_mu_);
    TeardownEngineLocked();
  }

  void TeardownEngineLocked() {
    if (stream_vad_) {
      SherpaMnnDestroyVoiceActivityDetector(stream_vad_);
      stream_vad_ = nullptr;
    }
    if (recognizer_) {
      SherpaMnnDestroyOnlineRecognizer(recognizer_);
      recognizer_ = nullptr;
    }
    engine_loaded_.store(false);
    loaded_dir_.clear();
    loaded_threads_ = 0;
  }

  bool ExecuteWavInference(AsrLang lang,
                           AsrMode mode,
                           int threads,
                           const std::string &wav_path,
                           std::string *out_text,
                           TelemetrySnapshot *out_tel,
                           std::string *err) {
    if (!EnsureEngineLoaded(lang, threads, err)) {
      return false;
    }

    std::vector<float> samples;
    if (!LoadWavMono16k(wav_path, &samples, err)) {
      return false;
    }

    std::lock_guard<std::mutex> lk(engine_mu_);
    const double audio_sec = static_cast<double>(samples.size()) / 16000.0;
    const double audio_ms = audio_sec * 1000.0;
    const std::vector<float> endpoint_tail_zeros(9600, 0.0f);
    const std::vector<float> final_tail_zeros(24000, 0.0f);

    MemoryBreakdown init_mem = CurrentMemoryBreakdown();
    InferencePerfTracker perf(init_mem.asr_mb);

    if (mode == AsrMode::kStreaming) {
      if (stream_vad_) SherpaMnnVoiceActivityDetectorReset(stream_vad_);
      const SherpaMnnOnlineStream *stream = SherpaMnnCreateOnlineStream(recognizer_);
      std::vector<std::string> finalized;
      std::string partial;
      double compute_ms = 0.0;
      double ttft_ms = -1.0;
      int vad_segs = 0;
      bool has_speech_since_reset = false;

      const size_t chunk = 960;  // 60 ms @ 16 kHz
      for (size_t pos = 0; pos < samples.size(); pos += chunk) {
        size_t n = std::min(chunk, samples.size() - pos);
        double c0 = MonotonicMs();
        bool vad_det = false;
        bool vad_ep = false;
        if (stream_vad_) {
          SherpaMnnVoiceActivityDetectorAcceptWaveform(
              stream_vad_, samples.data() + pos, static_cast<int32_t>(n));
          vad_det = SherpaMnnVoiceActivityDetectorDetected(stream_vad_) != 0;
          while (SherpaMnnVoiceActivityDetectorEmpty(stream_vad_) == 0) {
            const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(stream_vad_);
            if (seg) SherpaMnnDestroySpeechSegment(seg);
            SherpaMnnVoiceActivityDetectorPop(stream_vad_);
            vad_ep = true;
            ++vad_segs;
          }
        }
        if (vad_det || vad_ep) {
          has_speech_since_reset = true;
        }
        SherpaMnnOnlineStreamAcceptWaveform(
            stream, 16000, samples.data() + pos, static_cast<int32_t>(n));
        while (SherpaMnnIsOnlineStreamReady(recognizer_, stream) != 0) {
          SherpaMnnDecodeOnlineStream(recognizer_, stream);
        }
        std::string cur = ReadStreamText(recognizer_, stream);
        if (!cur.empty() && ttft_ms < 0.0) {
          ttft_ms = compute_ms + (MonotonicMs() - c0);
        }
        partial = cur;

        bool rec_ep = SherpaMnnOnlineStreamIsEndpoint(recognizer_, stream) != 0;
        if (vad_ep && (!partial.empty() ||
                       SherpaMnnIsOnlineStreamReady(recognizer_, stream) != 0 ||
                       has_speech_since_reset)) {
          SherpaMnnOnlineStreamAcceptWaveform(
              stream, 16000, endpoint_tail_zeros.data(),
              static_cast<int32_t>(endpoint_tail_zeros.size()));
          while (SherpaMnnIsOnlineStreamReady(recognizer_, stream) != 0) {
            SherpaMnnDecodeOnlineStream(recognizer_, stream);
          }
          cur = ReadStreamText(recognizer_, stream);
          if (!cur.empty() && ttft_ms < 0.0) {
            ttft_ms = compute_ms + (MonotonicMs() - c0);
          }
          partial = cur;
        }

        compute_ms += (MonotonicMs() - c0);
        if (rec_ep || vad_ep) {
          if (!partial.empty()) {
            finalized.push_back(partial);
            partial.clear();
          }
          if (!finalized.empty() || vad_ep) {
            SherpaMnnOnlineStreamReset(recognizer_, stream);
            has_speech_since_reset = false;
          }
        }

        perf.SampleIfDue([this]() { return CurrentMemoryBreakdown().asr_mb; });
      }

      double f0 = MonotonicMs();
      if (stream_vad_) {
        SherpaMnnVoiceActivityDetectorFlush(stream_vad_);
        while (SherpaMnnVoiceActivityDetectorEmpty(stream_vad_) == 0) {
          const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(stream_vad_);
          if (seg) SherpaMnnDestroySpeechSegment(seg);
          SherpaMnnVoiceActivityDetectorPop(stream_vad_);
          ++vad_segs;
        }
      }
      SherpaMnnOnlineStreamAcceptWaveform(
          stream, 16000, final_tail_zeros.data(), static_cast<int32_t>(final_tail_zeros.size()));
      SherpaMnnOnlineStreamInputFinished(stream);
      while (SherpaMnnIsOnlineStreamReady(recognizer_, stream) != 0) {
        SherpaMnnDecodeOnlineStream(recognizer_, stream);
        perf.SampleIfDue([this]() { return CurrentMemoryBreakdown().asr_mb; });
      }
      std::string tail_txt = ReadStreamText(recognizer_, stream);
      compute_ms += (MonotonicMs() - f0);
      if (!tail_txt.empty()) {
        if (ttft_ms < 0.0) ttft_ms = compute_ms;
        finalized.push_back(tail_txt);
      }
      SherpaMnnDestroyOnlineStream(stream);

      *out_text = JoinUtterances(finalized, lang);

      MemoryBreakdown end_mem = CurrentMemoryBreakdown();
      PerfFinalizeResult stats = perf.Finalize(end_mem.asr_mb);
      double sys_used_gb = 0.0, sys_total_gb = 0.0;
      ReadLinuxSystemMemoryGb(&sys_used_gb, &sys_total_gb);

      out_tel->cold_load_ms = last_cold_load_ms_;
      out_tel->first_token_ms = (ttft_ms >= 0.0) ? ttft_ms : compute_ms;
      out_tel->decode_ms = compute_ms;
      out_tel->audio_sec = audio_sec;
      out_tel->rtf = (audio_ms > 0.0) ? (compute_ms / audio_ms) : 0.0;
      out_tel->asr_mem_current_mb = end_mem.asr_mb;
      out_tel->asr_mem_avg_mb = stats.mem_avg_mb;
      out_tel->asr_mem_peak_mb = stats.mem_peak_mb;
      out_tel->ui_shell_mb = end_mem.ui_shell_mb;
      out_tel->total_proc_mb = end_mem.total_mb;
      out_tel->mem_is_pss = end_mem.is_pss;
      out_tel->asr_cpu_current_pct = stats.cpu_avg_pct;
      out_tel->asr_cpu_avg_pct = stats.cpu_avg_pct;
      out_tel->asr_cpu_peak_pct = stats.cpu_peak_pct;
      out_tel->cpu_percent = stats.cpu_avg_pct;
      out_tel->sys_cpu_other_pct =
          stats.has_sys_other ? stats.sys_other_cpu_pct : latest_sys_cpu_other_pct_;
      out_tel->sys_logical_cores = GetLinuxLogicalCores();
      out_tel->sys_mem_used_gb = std::max(0.0, sys_used_gb - end_mem.asr_mb / 1024.0);
      out_tel->sys_mem_total_gb = sys_total_gb;
      out_tel->vad_segments = std::max(vad_segs, out_text->empty() ? 0 : 1);
      out_tel->has_run = true;
      out_tel->last_run_was_file = true;
      return true;
    } else {
      // Offline file mode: Silero VAD speech segmentation + batch decode
      const double wall_t0 = MonotonicMs();
      std::vector<std::vector<float>> segments;
      const SherpaMnnVoiceActivityDetector *vad = CreateSileroVad(vad_path_);
      if (vad) {
        std::vector<float> padded(3200, 0.0f);
        padded.insert(padded.end(), samples.begin(), samples.end());
        padded.insert(padded.end(), 8000, 0.0f);
        const size_t win = 512;
        for (size_t pos = 0; pos < padded.size(); pos += win) {
          size_t n = std::min(win, padded.size() - pos);
          SherpaMnnVoiceActivityDetectorAcceptWaveform(
              vad, padded.data() + pos, static_cast<int32_t>(n));
          while (SherpaMnnVoiceActivityDetectorEmpty(vad) == 0) {
            const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(vad);
            if (seg && seg->n > 0 && seg->samples) {
              segments.emplace_back(seg->samples, seg->samples + seg->n);
            }
            if (seg) SherpaMnnDestroySpeechSegment(seg);
            SherpaMnnVoiceActivityDetectorPop(vad);
          }
          perf.SampleIfDue([this]() { return CurrentMemoryBreakdown().asr_mb; });
        }
        SherpaMnnVoiceActivityDetectorFlush(vad);
        while (SherpaMnnVoiceActivityDetectorEmpty(vad) == 0) {
          const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(vad);
          if (seg && seg->n > 0 && seg->samples) {
            segments.emplace_back(seg->samples, seg->samples + seg->n);
          }
          if (seg) SherpaMnnDestroySpeechSegment(seg);
          SherpaMnnVoiceActivityDetectorPop(vad);
        }
        SherpaMnnDestroyVoiceActivityDetector(vad);
        perf.SampleIfDue([this]() { return CurrentMemoryBreakdown().asr_mb; }, 2000000ULL);
      }

      int vad_count = static_cast<int>(segments.size());
      if (segments.empty()) {
        segments.push_back(samples);
      }

      std::vector<std::string> pieces;
      for (const auto &seg : segments) {
        if (seg.empty()) continue;
        const SherpaMnnOnlineStream *stream = SherpaMnnCreateOnlineStream(recognizer_);
        SherpaMnnOnlineStreamAcceptWaveform(
            stream, 16000, seg.data(), static_cast<int32_t>(seg.size()));
        SherpaMnnOnlineStreamAcceptWaveform(
            stream, 16000, final_tail_zeros.data(), static_cast<int32_t>(final_tail_zeros.size()));
        perf.SampleIfDue([this]() { return CurrentMemoryBreakdown().asr_mb; }, 2000000ULL);
        SherpaMnnOnlineStreamInputFinished(stream);
        while (SherpaMnnIsOnlineStreamReady(recognizer_, stream) != 0) {
          SherpaMnnDecodeOnlineStream(recognizer_, stream);
          perf.SampleIfDue([this]() { return CurrentMemoryBreakdown().asr_mb; });
        }
        std::string txt = ReadStreamText(recognizer_, stream);
        if (!txt.empty()) pieces.push_back(txt);
        SherpaMnnDestroyOnlineStream(stream);
      }

      const double compute_ms = MonotonicMs() - wall_t0;
      *out_text = JoinUtterances(pieces, lang);

      MemoryBreakdown end_mem = CurrentMemoryBreakdown();
      PerfFinalizeResult stats = perf.Finalize(end_mem.asr_mb);
      double sys_used_gb = 0.0, sys_total_gb = 0.0;
      ReadLinuxSystemMemoryGb(&sys_used_gb, &sys_total_gb);

      out_tel->cold_load_ms = last_cold_load_ms_;
      out_tel->first_token_ms = compute_ms;
      out_tel->decode_ms = compute_ms;
      out_tel->audio_sec = audio_sec;
      out_tel->rtf = (audio_ms > 0.0) ? (compute_ms / audio_ms) : 0.0;
      out_tel->asr_mem_current_mb = end_mem.asr_mb;
      out_tel->asr_mem_avg_mb = stats.mem_avg_mb;
      out_tel->asr_mem_peak_mb = stats.mem_peak_mb;
      out_tel->ui_shell_mb = end_mem.ui_shell_mb;
      out_tel->total_proc_mb = end_mem.total_mb;
      out_tel->mem_is_pss = end_mem.is_pss;
      out_tel->asr_cpu_current_pct = stats.cpu_avg_pct;
      out_tel->asr_cpu_avg_pct = stats.cpu_avg_pct;
      out_tel->asr_cpu_peak_pct = stats.cpu_peak_pct;
      out_tel->cpu_percent = stats.cpu_avg_pct;
      out_tel->sys_cpu_other_pct =
          stats.has_sys_other ? stats.sys_other_cpu_pct : latest_sys_cpu_other_pct_;
      out_tel->sys_logical_cores = GetLinuxLogicalCores();
      out_tel->sys_mem_used_gb = std::max(0.0, sys_used_gb - end_mem.asr_mb / 1024.0);
      out_tel->sys_mem_total_gb = sys_total_gb;
      out_tel->vad_segments = std::max(vad_count, out_text->empty() ? 0 : 1);
      out_tel->has_run = true;
      out_tel->last_run_was_file = true;
      return true;
    }
  }

  // Live Microphone via PulseAudio (parec) or ALSA (arecord)
  static bool CommandExistsInPath(const char *bin) {
    const char *path_env = getenv("PATH");
    if (!path_env) return false;
    std::istringstream iss(path_env);
    std::string dir;
    while (std::getline(iss, dir, ':')) {
      std::string cand = dir + "/" + bin;
      if (access(cand.c_str(), X_OK) == 0) return true;
    }
    return false;
  }

  void ToggleLiveMic() {
    if (mic_running_.load()) {
      StopLiveMic();
      return;
    }
    if (busy_.load()) return;

    if (selected_mode_ != AsrMode::kStreaming) {
      selected_mode_ = AsrMode::kStreaming;
    }

    std::string err;
    if (!EnsureEngineLoaded(selected_lang_, num_threads_, &err)) {
      SetFooterStatus(err, false);
      ShowManageModelsDialog();
      return;
    }
    telemetry_.cold_load_ms = last_cold_load_ms_;

    bool use_parec = CommandExistsInPath("parec");
    bool use_arecord = !use_parec && CommandExistsInPath("arecord");
    if (!use_parec && !use_arecord) {
      SetFooterStatus(
          "Neither 'parec' (pulseaudio-utils) nor 'arecord' (alsa-utils) found in PATH.", false);
      return;
    }

    int pfd[2] = {-1, -1};
    if (pipe(pfd) != 0) {
      SetFooterStatus("Failed creating audio capture pipe.", false);
      return;
    }

    pid_t pid = fork();
    if (pid == 0) {
      dup2(pfd[1], STDOUT_FILENO);
      int devnull = open("/dev/null", O_WRONLY);
      if (devnull >= 0) {
        dup2(devnull, STDERR_FILENO);
        close(devnull);
      }
      close(pfd[0]);
      close(pfd[1]);
      if (use_parec) {
        execlp("parec", "parec", "--format=s16le", "--rate=16000",
               "--channels=1", "--latency-msec=60", static_cast<char *>(nullptr));
      } else {
        execlp("arecord", "arecord", "-q", "-f", "S16_LE", "-r", "16000",
               "-c", "1", "-t", "raw", static_cast<char *>(nullptr));
      }
      _exit(127);
    }
    close(pfd[1]);

    mic_pid_ = pid;
    mic_pipe_fd_ = pfd[0];
    mic_running_.store(true);

    gtk_button_set_label(GTK_BUTTON(btn_live_mic_), "Stop Mic");
    gtk_style_context_remove_class(gtk_widget_get_style_context(btn_live_mic_), "btn-primary");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_live_mic_), "btn-danger");
    gtk_label_set_text(GTK_LABEL(lbl_tx_source_),
                       use_parec ? "Live Mic \xC2\xB7 PulseAudio 16kHz"
                                 : "Live Mic \xC2\xB7 ALSA 16kHz");
    SetFooterStatus("Listening on 16 kHz mono microphone (60 ms chunks)...", true);
    RefreshUiControls();

    AsrLang active_lang = selected_lang_;
    mic_thread_ = std::thread([this, active_lang]() {
      const SherpaMnnOnlineStream *stream = nullptr;
      {
        std::lock_guard<std::mutex> lk(engine_mu_);
        if (!recognizer_) {
          mic_running_.store(false);
          return;
        }
        if (stream_vad_) SherpaMnnVoiceActivityDetectorReset(stream_vad_);
        stream = SherpaMnnCreateOnlineStream(recognizer_);
      }

      const double n_cores = static_cast<double>(std::max(1, GetLinuxLogicalCores()));
      const std::vector<float> endpoint_tail_zeros(9600, 0.0f);
      const std::vector<float> final_tail_zeros(24000, 0.0f);
      std::vector<int16_t> pcm_buf(960);
      std::vector<float> f_buf(960);
      std::vector<std::string> finalized;
      std::string partial;
      std::string last_emitted_txt;
      double compute_ms = 0.0;
      double ttft_ms = -1.0;
      int64_t total_samples = 0;
      int vad_segs = 0;
      int chunk_counter = 0;
      bool has_speech_since_reset = false;

      uint64_t start_wall_ns = MonotonicNs();
      uint64_t start_proc_ns = ProcessCpuTimeNs();
      uint64_t prev_wall_ns = start_wall_ns;
      uint64_t prev_proc_ns = start_proc_ns;
      double cpu_cur_pct = 0.0;
      double cpu_avg_pct = 0.0;
      double cpu_peak_pct = 0.0;

      MemoryBreakdown m0 = CurrentMemoryBreakdown();
      double mem_sum_mb = m0.asr_mb;
      int mem_count = 1;
      double mem_peak_mb = m0.asr_mb;

      while (mic_running_.load()) {
        size_t need = pcm_buf.size() * sizeof(int16_t);
        size_t got = 0;
        uint8_t *dst = reinterpret_cast<uint8_t *>(pcm_buf.data());
        while (got < need && mic_running_.load()) {
          ssize_t r = read(mic_pipe_fd_, dst + got, need - got);
          if (r <= 0) {
            mic_running_.store(false);
            break;
          }
          got += static_cast<size_t>(r);
        }
        size_t nsamp = got / sizeof(int16_t);
        if (nsamp == 0) break;
        for (size_t i = 0; i < nsamp; ++i) {
          f_buf[i] = static_cast<float>(pcm_buf[i]) / 32768.0f;
        }

        double w0 = MonotonicMs();
        {
          std::lock_guard<std::mutex> lk(engine_mu_);
          if (!recognizer_ || !stream) break;
          bool vad_det = false;
          bool vad_ep = false;
          if (stream_vad_) {
            SherpaMnnVoiceActivityDetectorAcceptWaveform(
                stream_vad_, f_buf.data(), static_cast<int32_t>(nsamp));
            vad_det = SherpaMnnVoiceActivityDetectorDetected(stream_vad_) != 0;
            while (SherpaMnnVoiceActivityDetectorEmpty(stream_vad_) == 0) {
              const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(stream_vad_);
              if (seg) SherpaMnnDestroySpeechSegment(seg);
              SherpaMnnVoiceActivityDetectorPop(stream_vad_);
              vad_ep = true;
              ++vad_segs;
            }
          }
          if (vad_det || vad_ep) has_speech_since_reset = true;

          SherpaMnnOnlineStreamAcceptWaveform(
              stream, 16000, f_buf.data(), static_cast<int32_t>(nsamp));
          while (SherpaMnnIsOnlineStreamReady(recognizer_, stream) != 0) {
            SherpaMnnDecodeOnlineStream(recognizer_, stream);
          }
          partial = ReadStreamText(recognizer_, stream);
          if (!partial.empty() && ttft_ms < 0.0) {
            ttft_ms = compute_ms + (MonotonicMs() - w0);
          }

          bool rec_ep = SherpaMnnOnlineStreamIsEndpoint(recognizer_, stream) != 0;
          if (vad_ep && (!partial.empty() ||
                         SherpaMnnIsOnlineStreamReady(recognizer_, stream) != 0 ||
                         has_speech_since_reset)) {
            SherpaMnnOnlineStreamAcceptWaveform(
                stream, 16000, endpoint_tail_zeros.data(),
                static_cast<int32_t>(endpoint_tail_zeros.size()));
            while (SherpaMnnIsOnlineStreamReady(recognizer_, stream) != 0) {
              SherpaMnnDecodeOnlineStream(recognizer_, stream);
            }
            partial = ReadStreamText(recognizer_, stream);
            if (!partial.empty() && ttft_ms < 0.0) {
              ttft_ms = compute_ms + (MonotonicMs() - w0);
            }
          }

          if (rec_ep || vad_ep) {
            if (!partial.empty()) {
              finalized.push_back(partial);
              partial.clear();
            }
            if (!finalized.empty() || vad_ep) {
              SherpaMnnOnlineStreamReset(recognizer_, stream);
              has_speech_since_reset = false;
            }
          }
        }
        double chunk_ms = MonotonicMs() - w0;
        compute_ms += chunk_ms;
        total_samples += static_cast<int64_t>(nsamp);
        ++chunk_counter;

        std::vector<std::string> all_parts = finalized;
        if (!partial.empty()) all_parts.push_back(partial);
        std::string cur_txt = JoinUtterances(all_parts, active_lang);
        bool txt_changed = (cur_txt != last_emitted_txt);

        // Sample ASR Memory & CPU every 240 ms (4 x 60 ms chunks) or on transcript update
        if (chunk_counter % 4 == 0 || txt_changed) {
          last_emitted_txt = cur_txt;
          uint64_t now_w = MonotonicNs();
          uint64_t now_p = ProcessCpuTimeNs();
          if (now_w > prev_wall_ns && (now_w - prev_wall_ns) >= 40000000ULL) {
            double dt_w = static_cast<double>(now_w - prev_wall_ns);
            double dt_p = static_cast<double>(now_p >= prev_proc_ns ? (now_p - prev_proc_ns) : 0ULL);
            cpu_cur_pct = std::min(100.0, std::max(0.0, (dt_p / (dt_w * n_cores)) * 100.0));
            if (cpu_cur_pct > cpu_peak_pct) cpu_peak_pct = cpu_cur_pct;
            prev_wall_ns = now_w;
            prev_proc_ns = now_p;
          }
          if (now_w > start_wall_ns) {
            double tot_w = static_cast<double>(now_w - start_wall_ns);
            double tot_p = static_cast<double>(now_p >= start_proc_ns ? (now_p - start_proc_ns) : 0ULL);
            cpu_avg_pct = std::min(100.0, std::max(0.0, (tot_p / (tot_w * n_cores)) * 100.0));
            if (cpu_avg_pct > cpu_peak_pct) cpu_peak_pct = cpu_avg_pct;
          }

          MemoryBreakdown mem = CurrentMemoryBreakdown();
          mem_sum_mb += mem.asr_mb;
          ++mem_count;
          if (mem.asr_mb > mem_peak_mb) mem_peak_mb = mem.asr_mb;
          double avg_mem = mem_sum_mb / static_cast<double>(std::max(1, mem_count));
          double peak_mem = std::max(mem_peak_mb, avg_mem);

          double sys_used_gb = 0.0, sys_total_gb = 0.0;
          ReadLinuxSystemMemoryGb(&sys_used_gb, &sys_total_gb);

          TelemetrySnapshot snap;
          snap.cold_load_ms = last_cold_load_ms_;
          snap.first_token_ms = (ttft_ms >= 0.0) ? ttft_ms : compute_ms;
          snap.decode_ms = compute_ms;
          snap.audio_sec = static_cast<double>(total_samples) / 16000.0;
          snap.rtf = (snap.audio_sec > 0.0) ? (compute_ms / (snap.audio_sec * 1000.0)) : 0.0;
          snap.asr_mem_current_mb = mem.asr_mb;
          snap.asr_mem_avg_mb = avg_mem;
          snap.asr_mem_peak_mb = peak_mem;
          snap.ui_shell_mb = mem.ui_shell_mb;
          snap.total_proc_mb = mem.total_mb;
          snap.mem_is_pss = mem.is_pss;
          snap.asr_cpu_current_pct = cpu_cur_pct;
          snap.asr_cpu_avg_pct = cpu_avg_pct;
          snap.asr_cpu_peak_pct = cpu_peak_pct;
          snap.cpu_percent = cpu_avg_pct;
          snap.sys_logical_cores = static_cast<int>(n_cores);
          snap.sys_mem_used_gb = std::max(0.0, sys_used_gb - mem.asr_mb / 1024.0);
          snap.sys_mem_total_gb = sys_total_gb;
          snap.vad_segments = std::max(vad_segs, cur_txt.empty() ? 0 : 1);
          snap.has_run = total_samples > 0;
          snap.last_run_was_file = false;

          PostToMain([this, cur_txt, snap]() {
            if (shutting_down_.load() || !mic_running_.load()) return;
            char foot[160];
            snprintf(foot, sizeof(foot),
                     "Listening on Live Microphone (%.1f s captured) ...", snap.audio_sec);
            ApplyResultToUi(cur_txt, snap, "Live Mic \xC2\xB7 16 kHz", foot, false);
          });
        }
      }

      // Final flush when microphone stream stops
      std::string final_txt;
      TelemetrySnapshot final_snap;
      bool have_final = false;
      {
        std::lock_guard<std::mutex> lk(engine_mu_);
        if (stream && recognizer_) {
          double f0 = MonotonicMs();
          if (stream_vad_) {
            SherpaMnnVoiceActivityDetectorFlush(stream_vad_);
            while (SherpaMnnVoiceActivityDetectorEmpty(stream_vad_) == 0) {
              const SherpaMnnSpeechSegment *seg = SherpaMnnVoiceActivityDetectorFront(stream_vad_);
              if (seg) SherpaMnnDestroySpeechSegment(seg);
              SherpaMnnVoiceActivityDetectorPop(stream_vad_);
              ++vad_segs;
            }
          }
          SherpaMnnOnlineStreamAcceptWaveform(
              stream, 16000, final_tail_zeros.data(),
              static_cast<int32_t>(final_tail_zeros.size()));
          SherpaMnnOnlineStreamInputFinished(stream);
          while (SherpaMnnIsOnlineStreamReady(recognizer_, stream) != 0) {
            SherpaMnnDecodeOnlineStream(recognizer_, stream);
          }
          std::string tail = ReadStreamText(recognizer_, stream);
          compute_ms += (MonotonicMs() - f0);
          if (!tail.empty()) {
            if (ttft_ms < 0.0) ttft_ms = compute_ms;
            finalized.push_back(tail);
          }
          SherpaMnnDestroyOnlineStream(stream);
          stream = nullptr;

          if (total_samples > 0) {
            final_txt = JoinUtterances(finalized, active_lang);
            MemoryBreakdown mem = CurrentMemoryBreakdown();
            mem_sum_mb += mem.asr_mb;
            ++mem_count;
            if (mem.asr_mb > mem_peak_mb) mem_peak_mb = mem.asr_mb;
            double avg_mem = mem_sum_mb / static_cast<double>(std::max(1, mem_count));
            double peak_mem = std::max(mem_peak_mb, avg_mem);
            double sys_used_gb = 0.0, sys_total_gb = 0.0;
            ReadLinuxSystemMemoryGb(&sys_used_gb, &sys_total_gb);

            final_snap.cold_load_ms = last_cold_load_ms_;
            final_snap.first_token_ms = (ttft_ms >= 0.0) ? ttft_ms : compute_ms;
            final_snap.decode_ms = compute_ms;
            final_snap.audio_sec = static_cast<double>(total_samples) / 16000.0;
            final_snap.rtf =
                (final_snap.audio_sec > 0.0) ? (compute_ms / (final_snap.audio_sec * 1000.0)) : 0.0;
            final_snap.asr_mem_current_mb = mem.asr_mb;
            final_snap.asr_mem_avg_mb = avg_mem;
            final_snap.asr_mem_peak_mb = peak_mem;
            final_snap.ui_shell_mb = mem.ui_shell_mb;
            final_snap.total_proc_mb = mem.total_mb;
            final_snap.mem_is_pss = mem.is_pss;
            final_snap.asr_cpu_current_pct = 0.0;
            final_snap.asr_cpu_avg_pct = cpu_avg_pct;
            final_snap.asr_cpu_peak_pct = cpu_peak_pct;
            final_snap.cpu_percent = cpu_avg_pct;
            final_snap.sys_logical_cores = static_cast<int>(n_cores);
            final_snap.sys_mem_used_gb = std::max(0.0, sys_used_gb - mem.asr_mb / 1024.0);
            final_snap.sys_mem_total_gb = sys_total_gb;
            final_snap.vad_segments = std::max(vad_segs, final_txt.empty() ? 0 : 1);
            final_snap.has_run = true;
            final_snap.last_run_was_file = false;
            have_final = true;
          }
        }
      }

      if (have_final && !shutting_down_.load()) {
        PostToMain([this, final_txt, final_snap]() {
          if (shutting_down_.load()) return;
          ApplyResultToUi(final_txt, final_snap, "Live Mic \xC2\xB7 16 kHz",
                          "Microphone stopped", true);
          RefreshUiControls();
        });
      }
    });
  }

  void StopLiveMic() {
    if (!mic_running_.exchange(false) && mic_pid_ <= 0) {
      return;
    }
    if (mic_pid_ > 0) {
      kill(mic_pid_, SIGTERM);
    }
    if (mic_pipe_fd_ >= 0) {
      close(mic_pipe_fd_);
      mic_pipe_fd_ = -1;
    }
    if (mic_thread_.joinable()) {
      mic_thread_.join();
    }
    if (mic_pid_ > 0) {
      int st = 0;
      waitpid(mic_pid_, &st, 0);
      mic_pid_ = -1;
    }
    telemetry_.asr_cpu_current_pct = 0.0;
    if (btn_live_mic_ && !shutting_down_.load()) {
      gtk_button_set_label(GTK_BUTTON(btn_live_mic_), "Start Live Mic");
      gtk_style_context_remove_class(gtk_widget_get_style_context(btn_live_mic_), "btn-danger");
      gtk_style_context_add_class(gtk_widget_get_style_context(btn_live_mic_), "btn-primary");
      SetFooterStatus("Live microphone stopped.", true);
      RefreshUiControls();
    }
  }

  void PostToMain(std::function<void()> fn) {
    auto *heap_fn = new std::function<void()>(std::move(fn));
    g_idle_add(+[](gpointer data) -> gboolean {
      auto *f = static_cast<std::function<void()> *>(data);
      (*f)();
      delete f;
      return G_SOURCE_REMOVE;
    }, heap_fn);
  }

  void SelectLanguage(AsrLang lang) {
    if (IsConfigLocked() || selected_lang_ == lang) return;
    selected_lang_ = lang;
    ResetRunTelemetryForConfigChange();
    if (current_transcript_.empty()) {
      SetTranscriptPlaceholder();
    }
    RefreshUiControls();
    PreloadActiveModelAsync();
  }

  void SelectMode(AsrMode mode) {
    if (IsConfigLocked() || selected_mode_ == mode) return;
    selected_mode_ = mode;
    RefreshUiControls();
  }

  void SelectThreads(int t) {
    if (IsConfigLocked() || num_threads_ == t) return;
    num_threads_ = t;
    ResetRunTelemetryForConfigChange();
    RefreshUiControls();
    PreloadActiveModelAsync();
  }

  static void SetBadgeLabel(GtkWidget *lbl, const std::string &txt) {
    if (txt.empty()) {
      gtk_widget_hide(lbl);
    } else {
      gtk_label_set_text(GTK_LABEL(lbl), txt.c_str());
      gtk_widget_show(lbl);
    }
  }

  void RefreshTelemetryHud() {
    if (!card_rtf_.lbl_val) return;

    ModelStatus active_st = QueryModelStatus(selected_lang_);
    const bool is_stream = (selected_mode_ == AsrMode::kStreaming);
    const bool is_mic = mic_running_.load();

    // 1. RTF Card
    char buf[128];
    snprintf(buf, sizeof(buf), "%.4f", telemetry_.rtf);
    gtk_label_set_text(GTK_LABEL(card_rtf_.lbl_val), buf);
    if (telemetry_.rtf > 0.0001) {
      snprintf(buf, sizeof(buf), "%.1fx RT", 1.0 / telemetry_.rtf);
      SetBadgeLabel(card_rtf_.lbl_badge, buf);
    } else {
      SetBadgeLabel(card_rtf_.lbl_badge, "");
    }
    if (telemetry_.decode_ms > 0.0) {
      snprintf(buf, sizeof(buf), "Compute %.1f ms / %.1f s",
               telemetry_.decode_ms, telemetry_.audio_sec);
    } else {
      snprintf(buf, sizeof(buf), "ASR Compute / Audio");
    }
    gtk_label_set_text(GTK_LABEL(card_rtf_.lbl_primary), buf);
    snprintf(buf, sizeof(buf), "Cold Load: %.1f ms", telemetry_.cold_load_ms);
    gtk_label_set_text(GTK_LABEL(card_rtf_.lbl_sys), buf);

    // 2. Latency Card (TTFT vs Decode Latency)
    gtk_label_set_text(GTK_LABEL(card_lat_.lbl_title),
                       is_stream ? "FIRST TOKEN (TTFT)" : "DECODE LATENCY");
    SetBadgeLabel(card_lat_.lbl_badge, is_stream ? "60ms" : "VAD");
    double lat_val = is_stream ? telemetry_.first_token_ms : telemetry_.decode_ms;
    snprintf(buf, sizeof(buf), "%.1f ms", lat_val);
    gtk_label_set_text(GTK_LABEL(card_lat_.lbl_val), buf);
    if (is_stream) {
      snprintf(buf, sizeof(buf), "Total Compute: %.1f ms", telemetry_.decode_ms);
    } else {
      snprintf(buf, sizeof(buf), "VAD + Segment Decode");
    }
    gtk_label_set_text(GTK_LABEL(card_lat_.lbl_primary), buf);
    snprintf(buf, sizeof(buf), "Silero VAD: %d seg", telemetry_.vad_segments);
    gtk_label_set_text(GTK_LABEL(card_lat_.lbl_sys), buf);

    // 3. ASR Memory vs System RAM Card
    const char *mem_badge = is_mic
        ? "LIVE"
        : (telemetry_.has_run ? (telemetry_.last_run_was_file ? "FILE AVG" : "MIC") : "IDLE");
    SetBadgeLabel(card_mem_.lbl_badge, mem_badge);
    double mem_headline = (telemetry_.has_run && telemetry_.last_run_was_file && !is_mic)
        ? telemetry_.asr_mem_avg_mb
        : telemetry_.asr_mem_current_mb;
    snprintf(buf, sizeof(buf), "%.1f MB", mem_headline);
    gtk_label_set_text(GTK_LABEL(card_mem_.lbl_val), buf);

    if (telemetry_.has_run) {
      snprintf(buf, sizeof(buf), "ASR Avg %.1f \xC2\xB7 Peak %.1f MB",
               telemetry_.asr_mem_avg_mb, telemetry_.asr_mem_peak_mb);
    } else if (telemetry_.asr_mem_current_mb > 0.1) {
      snprintf(buf, sizeof(buf), "ASR Model Resident (Idle)");
    } else if (active_st.installed) {
      snprintf(buf, sizeof(buf), "ASR Standby (Ready)");
    } else {
      snprintf(buf, sizeof(buf), "No ASR Model Installed");
    }
    gtk_label_set_text(GTK_LABEL(card_mem_.lbl_primary), buf);

    double sys_mem_pct = (telemetry_.sys_mem_total_gb > 0.0)
        ? (telemetry_.sys_mem_used_gb * 100.0 / telemetry_.sys_mem_total_gb)
        : 0.0;
    snprintf(buf, sizeof(buf), "Sys %.1f/%.0f GB (%.0f%%) \xC2\xB7 UI %.0fM",
             telemetry_.sys_mem_used_gb, telemetry_.sys_mem_total_gb,
             sys_mem_pct, telemetry_.ui_shell_mb);
    gtk_label_set_text(GTK_LABEL(card_mem_.lbl_sys), buf);

    // 4. ASR CPU Load vs System Other CPU Card
    if (is_mic) {
      snprintf(buf, sizeof(buf), "LIVE %dT", num_threads_);
    } else if (telemetry_.has_run && telemetry_.last_run_was_file) {
      snprintf(buf, sizeof(buf), "AVG %dT", num_threads_);
    } else {
      snprintf(buf, sizeof(buf), "%dT", num_threads_);
    }
    SetBadgeLabel(card_cpu_.lbl_badge, buf);

    double cpu_headline = is_mic
        ? telemetry_.asr_cpu_current_pct
        : ((telemetry_.has_run && telemetry_.last_run_was_file)
               ? telemetry_.asr_cpu_avg_pct
               : telemetry_.asr_cpu_current_pct);
    snprintf(buf, sizeof(buf), "%.1f %%", cpu_headline);
    gtk_label_set_text(GTK_LABEL(card_cpu_.lbl_val), buf);

    if (telemetry_.has_run) {
      snprintf(buf, sizeof(buf), "ASR Avg %.1f%% \xC2\xB7 Peak %.1f%%",
               telemetry_.asr_cpu_avg_pct, telemetry_.asr_cpu_peak_pct);
    } else {
      snprintf(buf, sizeof(buf), "ASR Idle (%d-Thread Engine)", num_threads_);
    }
    gtk_label_set_text(GTK_LABEL(card_cpu_.lbl_primary), buf);

    snprintf(buf, sizeof(buf), "Sys Other %.1f%% \xC2\xB7 %d-Core",
             telemetry_.sys_cpu_other_pct, std::max(1, telemetry_.sys_logical_cores));
    gtk_label_set_text(GTK_LABEL(card_cpu_.lbl_sys), buf);
  }

  void RefreshUiControls() {
    ModelStatus zh_st = QueryModelStatus(AsrLang::kZh);
    ModelStatus en_st = QueryModelStatus(AsrLang::kEn);
    ModelStatus active_st = (selected_lang_ == AsrLang::kZh) ? zh_st : en_st;

    GtkStyleContext *badge_ctx = gtk_widget_get_style_context(lbl_model_badge_);
    gtk_style_context_remove_class(badge_ctx, "status-ready");
    gtk_style_context_remove_class(badge_ctx, "status-missing");
    if (active_st.installed) {
      gtk_label_set_text(GTK_LABEL(lbl_model_badge_),
                         selected_lang_ == AsrLang::kZh
                             ? "\xE2\x97\x8F Ready \xC2\xB7 ZH 28M"
                             : "\xE2\x97\x8F Ready \xC2\xB7 EN 24M");
      gtk_style_context_add_class(badge_ctx, "status-ready");
    } else {
      gtk_label_set_text(GTK_LABEL(lbl_model_badge_), "\xE2\x97\x8F Not Installed");
      gtk_style_context_add_class(badge_ctx, "status-missing");
    }

    auto toggle_cls = [](GtkWidget *w, const char *cls, bool on) {
      GtkStyleContext *c = gtk_widget_get_style_context(w);
      if (on) gtk_style_context_add_class(c, cls);
      else gtk_style_context_remove_class(c, cls);
    };

    toggle_cls(btn_lang_zh_, "lang-active", selected_lang_ == AsrLang::kZh);
    toggle_cls(btn_lang_en_, "lang-active", selected_lang_ == AsrLang::kEn);
    toggle_cls(btn_mode_stream_, "mode-active", selected_mode_ == AsrMode::kStreaming);
    toggle_cls(btn_mode_offline_, "mode-active", selected_mode_ == AsrMode::kOffline);

    const bool locked = IsConfigLocked();
    gtk_widget_set_sensitive(btn_lang_zh_, !locked);
    gtk_widget_set_sensitive(btn_lang_en_, !locked);
    gtk_widget_set_sensitive(btn_mode_stream_, !locked);
    gtk_widget_set_sensitive(btn_mode_offline_, !locked);
    gtk_widget_set_sensitive(btn_models_, !locked);

    GtkStyleContext *cpu_ctx = gtk_widget_get_style_context(lbl_cpu_caption_);
    if (locked) {
      gtk_label_set_text(GTK_LABEL(lbl_cpu_caption_), "LOCK \xC2\xB7 CPU:");
      gtk_style_context_remove_class(cpu_ctx, "subtitle-main");
      gtk_style_context_add_class(cpu_ctx, "cpu-locked");
    } else {
      gtk_label_set_text(GTK_LABEL(lbl_cpu_caption_), "CPU:");
      gtk_style_context_remove_class(cpu_ctx, "cpu-locked");
      gtk_style_context_add_class(cpu_ctx, "subtitle-main");
    }

    const int thread_vals[3] = {1, 2, 4};
    for (int i = 0; i < 3; ++i) {
      toggle_cls(btn_threads_[i], "thread-active", num_threads_ == thread_vals[i]);
      gtk_widget_set_sensitive(btn_threads_[i], !locked);
      std::string tip = locked
          ? "Stop recording or wait for transcription to complete before changing CPU threads."
          : ("Run ASR engine with " + std::to_string(thread_vals[i]) +
             (thread_vals[i] > 1 ? " CPU threads" : " CPU thread"));
      gtk_widget_set_tooltip_text(btn_threads_[i], tip.c_str());
    }

    const bool is_stream = (selected_mode_ == AsrMode::kStreaming);
    gtk_widget_set_visible(btn_live_mic_, is_stream);
    gtk_widget_set_sensitive(btn_live_mic_, !busy_.load());
    gtk_widget_set_sensitive(btn_sample_, !locked);
    gtk_widget_set_sensitive(btn_wav_, !locked);

    GtkStyleContext *smp_ctx = gtk_widget_get_style_context(btn_sample_);
    if (is_stream) {
      gtk_button_set_label(GTK_BUTTON(btn_sample_), "Sample (4.0s)");
      gtk_style_context_remove_class(smp_ctx, "btn-primary");
      gtk_style_context_add_class(smp_ctx, "btn-action");
      gtk_button_set_label(GTK_BUTTON(btn_wav_), "Stream WAV...");
    } else {
      gtk_button_set_label(GTK_BUTTON(btn_sample_), "Transcribe Sample (4.0s)");
      gtk_style_context_remove_class(smp_ctx, "btn-action");
      gtk_style_context_add_class(smp_ctx, "btn-primary");
      gtk_button_set_label(GTK_BUTTON(btn_wav_), "Select WAV File...");
    }

    RefreshTelemetryHud();
  }

  void SetTranscriptPlaceholder() {
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(txt_view_));
    ModelStatus st = QueryModelStatus(selected_lang_);
    std::string msg = st.installed
        ? "Click 'Sample (4.0s)', 'Start Live Mic', or 'Stream WAV...' to run 100% local speech recognition."
        : "No ASR model weights are bundled in the installer. Click 'Manage Models' above to import "
          "VoxNexus-ASR-zh-mnn.zip or VoxNexus-ASR-en-mnn.zip.";
    gtk_text_buffer_set_text(buf, msg.c_str(), -1);
    current_transcript_.clear();
  }

  void ApplyIncomingTelemetry(const TelemetrySnapshot &incoming) {
    TelemetrySnapshot merged = incoming;
    if (merged.sys_cpu_other_pct <= 0.0 && latest_sys_cpu_other_pct_ > 0.0) {
      merged.sys_cpu_other_pct = latest_sys_cpu_other_pct_;
    } else if (merged.sys_cpu_other_pct > 0.0) {
      latest_sys_cpu_other_pct_ = merged.sys_cpu_other_pct;
    }
    telemetry_ = merged;
  }

  void ApplyResultToUi(const std::string &transcript,
                       const TelemetrySnapshot &tel,
                       const std::string &source_tag,
                       const std::string &footer_prefix,
                       bool completed) {
    current_transcript_ = transcript;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(txt_view_));
    gtk_text_buffer_set_text(buf, transcript.c_str(), -1);
    gtk_label_set_text(GTK_LABEL(lbl_tx_source_), source_tag.c_str());

    ApplyIncomingTelemetry(tel);
    RefreshTelemetryHud();

    if (completed) {
      char foot_buf[240];
      double disp_lat =
          (selected_mode_ == AsrMode::kStreaming) ? telemetry_.first_token_ms : telemetry_.decode_ms;
      snprintf(foot_buf, sizeof(foot_buf),
               "\xE2\x97\x8F %s \xC2\xB7 RTF %.4f \xC2\xB7 %s %.1f ms",
               footer_prefix.c_str(), telemetry_.rtf,
               selected_mode_ == AsrMode::kStreaming ? "TTFT" : "Decode",
               disp_lat);
      gtk_label_set_text(GTK_LABEL(lbl_footer_left_), foot_buf);
    } else {
      SetFooterStatus(footer_prefix, true);
    }
  }

  void SetFooterStatus(const std::string &msg, bool ok) {
    std::string full = std::string("\xE2\x97\x8F ") + msg;
    (void)ok;
    gtk_label_set_text(GTK_LABEL(lbl_footer_left_), full.c_str());
  }

  void CopyTranscript() {
    if (current_transcript_.empty()) return;
    GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    gtk_clipboard_set_text(cb, current_transcript_.c_str(), -1);
    SetFooterStatus("Copied transcript to clipboard.", true);
  }

  void ClearTranscript() {
    current_transcript_.clear();
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(txt_view_));
    gtk_text_buffer_set_text(buf, "", -1);
    gtk_label_set_text(GTK_LABEL(lbl_tx_source_), "Cleared");
    SetFooterStatus("Transcript cleared.", true);
  }

  void RunBundledSampleAsync() {
    if (IsConfigLocked()) return;
    std::string sample = FindResource(selected_lang_ == AsrLang::kZh
                                          ? "sample_zh_16k.wav"
                                          : "sample_en_16k.wav");
    if (sample.empty()) {
      SetFooterStatus("Bundled sample WAV not found in share/voxnexus-openasr/samples.", false);
      return;
    }
    RunWavFileAsync(sample);
  }

  void PickAndRunWavFile() {
    if (IsConfigLocked()) return;
    GtkFileChooserNative *dlg = gtk_file_chooser_native_new(
        "Select 16 kHz / PCM WAV Audio File",
        ActiveTransientParent(),
        GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Transcribe",
        "_Cancel");
    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(dlg), TRUE);
    GtkFileFilter *flt = gtk_file_filter_new();
    gtk_file_filter_set_name(flt, "WAV Audio (*.wav)");
    gtk_file_filter_add_pattern(flt, "*.wav");
    gtk_file_filter_add_pattern(flt, "*.WAV");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), flt);

    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
      char *fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
      if (fn) {
        std::string wav_path(fn);
        g_free(fn);
        g_object_unref(dlg);
        RunWavFileAsync(wav_path);
        return;
      }
    }
    g_object_unref(dlg);
  }

  void RunWavFileAsync(const std::string &wav_path) {
    if (IsConfigLocked()) return;
    if (!QueryModelStatus(selected_lang_).installed) {
      SetFooterStatus("Model weights not installed yet. Opening Manage Models...", false);
      ShowManageModelsDialog();
      return;
    }
    busy_.store(true);
    AsrLang lang = selected_lang_;
    AsrMode mode = selected_mode_;
    int threads = num_threads_;
    std::string bname = BaseName(wav_path);
    gtk_label_set_text(GTK_LABEL(lbl_tx_source_),
                       ((mode == AsrMode::kStreaming ? "Stream \xC2\xB7 " : "Offline \xC2\xB7 ") + bname).c_str());
    SetFooterStatus("Running local MNN inference on " + bname + " ...", true);
    RefreshUiControls();

    std::thread([this, lang, mode, threads, wav_path, bname]() {
      std::string txt, err;
      TelemetrySnapshot tel;
      bool ok = ExecuteWavInference(lang, mode, threads, wav_path, &txt, &tel, &err);
      PostToMain([this, ok, mode, bname, txt, tel, err]() {
        if (shutting_down_.load()) return;
        busy_.store(false);
        if (!ok) {
          RefreshUiControls();
          SetFooterStatus(err, false);
          return;
        }
        TelemetrySnapshot idle_done = tel;
        idle_done.asr_cpu_current_pct = tel.asr_cpu_avg_pct;
        std::string tag =
            std::string(mode == AsrMode::kStreaming ? "Stream \xC2\xB7 " : "Offline \xC2\xB7 ") +
            bname;
        std::string prefix =
            std::string(mode == AsrMode::kStreaming ? "Streaming complete \xC2\xB7 "
                                                    : "Offline complete \xC2\xB7 ") +
            bname;
        ApplyResultToUi(txt, idle_done, tag, prefix, true);
        RefreshUiControls();
      });
    }).detach();
  }

  static void OpenExternalUrl(GtkWindow *parent, const char *url) {
    GError *err = nullptr;
    if (!gtk_show_uri_on_window(parent, url, GDK_CURRENT_TIME, &err)) {
      if (err) g_error_free(err);
      pid_t pid = fork();
      if (pid == 0) {
        execlp("xdg-open", "xdg-open", url, static_cast<char *>(nullptr));
        _exit(0);
      }
    }
  }

  static void OpenLocalFolder(GtkWindow *parent, const std::string &dir_path) {
    MkdirRecursive(dir_path);
    gchar *uri = g_filename_to_uri(dir_path.c_str(), nullptr, nullptr);
    if (uri) {
      OpenExternalUrl(parent, uri);
      g_free(uri);
    } else {
      pid_t pid = fork();
      if (pid == 0) {
        execlp("xdg-open", "xdg-open", dir_path.c_str(), static_cast<char *>(nullptr));
        _exit(0);
      }
    }
  }

  // Manage Models Modal Window (Standard top-level modal GtkWindow for zero X11 CSD shadow frame)
  GtkWidget *CreateManageModelsWindow(bool auto_mode = false) {
    if (models_win_ && !auto_mode) {
      gtk_window_present(GTK_WINDOW(models_win_));
      return models_win_;
    }

    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Manage Models - VoxNexus OpenASR");
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(main_win_));
    gtk_window_set_modal(GTK_WINDOW(win), auto_mode ? FALSE : TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 720, 640);
    gtk_widget_set_size_request(win, 720, 640);
    gtk_style_context_add_class(gtk_widget_get_style_context(win), "modal-root");

    models_win_ = win;
    g_signal_connect(win, "destroy", G_CALLBACK(+[](GtkWidget *w, gpointer d) {
                       auto *self = static_cast<OpenAsrGtkApp *>(d);
                       if (self->models_win_ == w) self->models_win_ = nullptr;
                     }),
                     this);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 9);
    gtk_widget_set_margin_start(vbox, 18);
    gtk_widget_set_margin_end(vbox, 18);
    gtk_widget_set_margin_top(vbox, 15);
    gtk_widget_set_margin_bottom(vbox, 15);
    gtk_container_add(GTK_CONTAINER(win), vbox);

    // Header
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *hv = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *ht = gtk_label_new("Model Manager \xC2\xB7 Gated MNN Weights");
    gtk_widget_set_halign(ht, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(ht), "title-main");
    GtkWidget *hs = gtk_label_new(
        "Zero bundled ASR weights \xC2\xB7 4 local & Hugging Face import channels");
    gtk_widget_set_halign(hs, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(hs), "subtitle-main");
    gtk_box_pack_start(GTK_BOX(hv), ht, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hv), hs, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hdr), hv, TRUE, TRUE, 0);

    GtkWidget *btn_done = gtk_button_new_with_label("Done");
    gtk_widget_set_valign(btn_done, GTK_ALIGN_CENTER);
    g_signal_connect_swapped(btn_done, "clicked", G_CALLBACK(gtk_widget_destroy), win);
    gtk_box_pack_start(GTK_BOX(hdr), btn_done, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), hdr, FALSE, FALSE, 0);

    // Installed status badges
    ModelStatus zh_st = QueryModelStatus(AsrLang::kZh);
    ModelStatus en_st = QueryModelStatus(AsrLang::kEn);
    auto fmt_st = [](const char *label, const ModelStatus &s) {
      std::ostringstream oss;
      oss << "\xE2\x97\x8F  " << label << " \xC2\xB7 ";
      if (s.installed) {
        oss << "Ready (" << std::fixed << std::setprecision(1)
            << (static_cast<double>(s.total_bytes) / (1024.0 * 1024.0)) << " MB)";
      } else {
        oss << "Not Installed";
      }
      return oss.str();
    };

    GtkWidget *st_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_set_homogeneous(GTK_BOX(st_row), TRUE);
    GtkWidget *lbl_zh_pill = gtk_label_new(fmt_st("Chinese (ZH-28M)", zh_st).c_str());
    GtkWidget *lbl_en_pill = gtk_label_new(fmt_st("English (EN-24M)", en_st).c_str());
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_zh_pill),
                                zh_st.installed ? "status-ready" : "status-missing");
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_en_pill),
                                en_st.installed ? "status-ready" : "status-missing");
    gtk_box_pack_start(GTK_BOX(st_row), lbl_zh_pill, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(st_row), lbl_en_pill, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), st_row, FALSE, FALSE, 0);

    GtkWidget *lbl_feedback =
        gtk_label_new(("Local drop folder: " + model_root_ + "/{zh,en}").c_str());
    gtk_widget_set_halign(lbl_feedback, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(lbl_feedback), PANGO_ELLIPSIZE_MIDDLE);
    gtk_style_context_add_class(gtk_widget_get_style_context(lbl_feedback), "strip-mono");

    auto refresh_modal = [this, lbl_zh_pill, lbl_en_pill, fmt_st]() {
      ModelStatus z = QueryModelStatus(AsrLang::kZh);
      ModelStatus e = QueryModelStatus(AsrLang::kEn);
      gtk_label_set_text(GTK_LABEL(lbl_zh_pill), fmt_st("Chinese (ZH-28M)", z).c_str());
      gtk_label_set_text(GTK_LABEL(lbl_en_pill), fmt_st("English (EN-24M)", e).c_str());
      GtkStyleContext *zc = gtk_widget_get_style_context(lbl_zh_pill);
      GtkStyleContext *ec = gtk_widget_get_style_context(lbl_en_pill);
      gtk_style_context_remove_class(zc, "status-ready");
      gtk_style_context_remove_class(zc, "status-missing");
      gtk_style_context_remove_class(ec, "status-ready");
      gtk_style_context_remove_class(ec, "status-missing");
      gtk_style_context_add_class(zc, z.installed ? "status-ready" : "status-missing");
      gtk_style_context_add_class(ec, e.installed ? "status-ready" : "status-missing");
      if (current_transcript_.empty()) SetTranscriptPlaceholder();
      RefreshUiControls();
    };

    // Gate & Commercial License Banner
    GtkWidget *gate_card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_style_context_add_class(gtk_widget_get_style_context(gate_card), "card");
    GtkWidget *gt = gtk_label_new("Gated Model Access & Commercial Registration");
    gtk_widget_set_halign(gt, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(gt), "strip-vad");
    GtkWidget *gd = gtk_label_new(
        "Official 8-bit MNN weights (voxnexusai/VoxNexus-ASR-zh-28M-v1 & en-24M-v1) are free for "
        "evaluation and research. Submit the Hugging Face gate form once, and register before "
        "commercial deployment at voxnexus.ai/community-license/register.");
    gtk_label_set_line_wrap(GTK_LABEL(gd), TRUE);
    gtk_label_set_xalign(GTK_LABEL(gd), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(gd), "subtitle-main");

    GtkWidget *gbtns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *btn_hf = gtk_button_new_with_label("Open Hugging Face Models");
    g_signal_connect(btn_hf, "clicked", G_CALLBACK(+[](GtkButton *b, gpointer) {
                       GtkWidget *tl = gtk_widget_get_toplevel(GTK_WIDGET(b));
                       OpenExternalUrl(GTK_WINDOW(tl), kHfOrgUrl);
                     }),
                     nullptr);
    GtkWidget *btn_comm = gtk_button_new_with_label("Commercial License Portal");
    g_signal_connect(btn_comm, "clicked", G_CALLBACK(+[](GtkButton *b, gpointer) {
                       GtkWidget *tl = gtk_widget_get_toplevel(GTK_WIDGET(b));
                       OpenExternalUrl(GTK_WINDOW(tl), kCommercialUrl);
                     }),
                     nullptr);
    gtk_box_pack_start(GTK_BOX(gbtns), btn_hf, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gbtns), btn_comm, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gate_card), gt, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gate_card), gd, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gate_card), gbtns, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), gate_card, FALSE, FALSE, 0);

    auto make_channel = [&](const char *num, const char *title, const std::string &desc) -> GtkWidget * {
      GtkWidget *c = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
      gtk_style_context_add_class(gtk_widget_get_style_context(c), "card");
      GtkWidget *r = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
      GtkWidget *n = gtk_label_new(num);
      gtk_style_context_add_class(gtk_widget_get_style_context(n), "channel-num");
      GtkWidget *t = gtk_label_new(title);
      gtk_widget_set_halign(t, GTK_ALIGN_START);
      gtk_box_pack_start(GTK_BOX(r), n, FALSE, FALSE, 0);
      gtk_box_pack_start(GTK_BOX(r), t, FALSE, FALSE, 0);
      GtkWidget *d = gtk_label_new(desc.c_str());
      gtk_label_set_line_wrap(GTK_LABEL(d), TRUE);
      gtk_label_set_xalign(GTK_LABEL(d), 0.0f);
      gtk_style_context_add_class(gtk_widget_get_style_context(d), "subtitle-main");
      gtk_box_pack_start(GTK_BOX(c), r, FALSE, FALSE, 0);
      gtk_box_pack_start(GTK_BOX(c), d, FALSE, FALSE, 0);
      gtk_box_pack_start(GTK_BOX(vbox), c, FALSE, FALSE, 0);
      return c;
    };

    // Channel 1: Import .zip Archive
    GtkWidget *ch1 = make_channel(
        "1", "Import Single-File .zip Archive (Recommended \xC2\xB7 No Token Needed)",
        "Pick VoxNexus-ASR-zh-mnn.zip (29.51 MiB) or VoxNexus-ASR-en-mnn.zip (24.50 MiB); "
        "verified via <zlib.h> CRC-32 with companion LICENSE & NOTICE preserved.");
    GtkWidget *ch1_btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *btn_zip_zh = gtk_button_new_with_label("Import ZH-28M .zip...");
    GtkWidget *btn_zip_en = gtk_button_new_with_label("Import EN-24M .zip...");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_zip_zh), "btn-cyan");

    struct ModalCtx {
      OpenAsrGtkApp *app;
      GtkWidget *win;
      GtkWidget *entry_tok;
      GtkWidget *lbl_fb;
      std::function<void()> refresh;
    };
    auto *mctx = new ModalCtx{this, win, nullptr, lbl_feedback, refresh_modal};
    g_object_set_data_full(G_OBJECT(win), "mctx", mctx,
                           +[](gpointer p) { delete static_cast<ModalCtx *>(p); });

    auto zip_cb = +[](GtkButton *b, gpointer p) {
      auto *ctx = static_cast<ModalCtx *>(p);
      AsrLang lang = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "lang")) == 0
                         ? AsrLang::kZh
                         : AsrLang::kEn;
      GtkFileChooserNative *fc = gtk_file_chooser_native_new(
          "Select VoxNexus-ASR Model .zip Bundle", GTK_WINDOW(ctx->win),
          GTK_FILE_CHOOSER_ACTION_OPEN, "_Import", "_Cancel");
      gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(fc), TRUE);
      GtkFileFilter *flt = gtk_file_filter_new();
      gtk_file_filter_set_name(flt, "ZIP Model Bundle (*.zip)");
      gtk_file_filter_add_pattern(flt, "*.zip");
      gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(fc), flt);
      if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(fc)) == GTK_RESPONSE_ACCEPT) {
        char *fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(fc));
        if (fn) {
          std::string msg;
          bool ok = ctx->app->ImportZipForLang(lang, fn, &msg);
          gtk_label_set_text(GTK_LABEL(ctx->lbl_fb), msg.c_str());
          ctx->refresh();
          if (ok && lang == ctx->app->selected_lang_) {
            ctx->app->PreloadActiveModelAsync();
          }
          g_free(fn);
        }
      }
      g_object_unref(fc);
    };
    g_object_set_data(G_OBJECT(btn_zip_zh), "lang", GINT_TO_POINTER(0));
    g_object_set_data(G_OBJECT(btn_zip_en), "lang", GINT_TO_POINTER(1));
    g_signal_connect(btn_zip_zh, "clicked", G_CALLBACK(zip_cb), mctx);
    g_signal_connect(btn_zip_en, "clicked", G_CALLBACK(zip_cb), mctx);
    gtk_box_pack_start(GTK_BOX(ch1_btns), btn_zip_zh, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ch1_btns), btn_zip_en, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ch1), ch1_btns, FALSE, FALSE, 0);

    // Channel 2: Download with HF_TOKEN
    GtkWidget *ch2 = make_channel(
        "2", "Download with Hugging Face Read Token (HF_TOKEN)",
        "Fetches gated ZIP archive over HTTPS from huggingface.co/voxnexusai using curl.");
    GtkWidget *ch2_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *entry_tok = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry_tok), "Paste Read token: hf_...");
    gtk_entry_set_visibility(GTK_ENTRY(entry_tok), FALSE);
    mctx->entry_tok = entry_tok;
    GtkWidget *btn_dl_zh = gtk_button_new_with_label("Download ZH-28M");
    GtkWidget *btn_dl_en = gtk_button_new_with_label("Download EN-24M");
    auto dl_cb = +[](GtkButton *b, gpointer p) {
      auto *ctx = static_cast<ModalCtx *>(p);
      AsrLang lang = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "lang")) == 0
                         ? AsrLang::kZh
                         : AsrLang::kEn;
      std::string tok = gtk_entry_get_text(GTK_ENTRY(ctx->entry_tok));
      gtk_label_set_text(GTK_LABEL(ctx->lbl_fb), "Downloading from huggingface.co/voxnexusai ...");
      while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
      std::string msg;
      bool ok = ctx->app->DownloadWithHfToken(lang, tok, &msg);
      gtk_label_set_text(GTK_LABEL(ctx->lbl_fb), msg.c_str());
      ctx->refresh();
      if (ok && lang == ctx->app->selected_lang_) {
        ctx->app->PreloadActiveModelAsync();
      }
    };
    g_object_set_data(G_OBJECT(btn_dl_zh), "lang", GINT_TO_POINTER(0));
    g_object_set_data(G_OBJECT(btn_dl_en), "lang", GINT_TO_POINTER(1));
    g_signal_connect(btn_dl_zh, "clicked", G_CALLBACK(dl_cb), mctx);
    g_signal_connect(btn_dl_en, "clicked", G_CALLBACK(dl_cb), mctx);
    gtk_box_pack_start(GTK_BOX(ch2_row), entry_tok, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(ch2_row), btn_dl_zh, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ch2_row), btn_dl_en, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ch2), ch2_row, FALSE, FALSE, 0);

    // Channel 3 & 4: Select Folder, Open/Rescan/Clear Local XDG Drop Directory
    GtkWidget *ch3 = make_channel(
        "3", "Local Folder Import & XDG Drop Directory",
        "Pick an unzipped folder or drop files/.zip into " + model_root_ + "/{zh,en} and click Rescan.");
    GtkWidget *ch3_btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 7);
    GtkWidget *btn_dir_zh = gtk_button_new_with_label("ZH Folder...");
    GtkWidget *btn_dir_en = gtk_button_new_with_label("EN Folder...");
    GtkWidget *btn_open_drop = gtk_button_new_with_label("Open Drop Folder");
    GtkWidget *btn_rescan = gtk_button_new_with_label("Rescan");
    GtkWidget *btn_clear_mod = gtk_button_new_with_label("Clear Models");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_clear_mod), "btn-danger-soft");

    auto dir_cb = +[](GtkButton *b, gpointer p) {
      auto *ctx = static_cast<ModalCtx *>(p);
      AsrLang lang = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "lang")) == 0
                         ? AsrLang::kZh
                         : AsrLang::kEn;
      GtkFileChooserNative *fc = gtk_file_chooser_native_new(
          "Select Unzipped Model Directory", GTK_WINDOW(ctx->win),
          GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "_Select", "_Cancel");
      gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(fc), TRUE);
      if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(fc)) == GTK_RESPONSE_ACCEPT) {
        char *fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(fc));
        if (fn) {
          std::string msg;
          bool ok = ctx->app->ImportFolderForLang(lang, fn, &msg);
          gtk_label_set_text(GTK_LABEL(ctx->lbl_fb), msg.c_str());
          ctx->refresh();
          if (ok && lang == ctx->app->selected_lang_) {
            ctx->app->PreloadActiveModelAsync();
          }
          g_free(fn);
        }
      }
      g_object_unref(fc);
    };
    g_object_set_data(G_OBJECT(btn_dir_zh), "lang", GINT_TO_POINTER(0));
    g_object_set_data(G_OBJECT(btn_dir_en), "lang", GINT_TO_POINTER(1));
    g_signal_connect(btn_dir_zh, "clicked", G_CALLBACK(dir_cb), mctx);
    g_signal_connect(btn_dir_en, "clicked", G_CALLBACK(dir_cb), mctx);
    g_signal_connect(btn_open_drop, "clicked", G_CALLBACK(+[](GtkButton *, gpointer p) {
                       auto *ctx = static_cast<ModalCtx *>(p);
                       OpenLocalFolder(GTK_WINDOW(ctx->win), ctx->app->model_root_);
                       gtk_label_set_text(
                           GTK_LABEL(ctx->lbl_fb),
                           ("Opened local drop directory: " + ctx->app->model_root_).c_str());
                     }),
                     mctx);
    g_signal_connect(btn_rescan, "clicked", G_CALLBACK(+[](GtkButton *, gpointer p) {
                       auto *ctx = static_cast<ModalCtx *>(p);
                       std::string msg;
                       ctx->app->ScanLocalDropFolders(&msg);
                       ctx->refresh();
                       gtk_label_set_text(GTK_LABEL(ctx->lbl_fb), msg.c_str());
                     }),
                     mctx);
    g_signal_connect(btn_clear_mod, "clicked", G_CALLBACK(+[](GtkButton *, gpointer p) {
                       auto *ctx = static_cast<ModalCtx *>(p);
                       std::string msg;
                       ctx->app->ClearInstalledModels(&msg);
                       ctx->refresh();
                       gtk_label_set_text(GTK_LABEL(ctx->lbl_fb), msg.c_str());
                     }),
                     mctx);

    gtk_box_pack_start(GTK_BOX(ch3_btns), btn_dir_zh, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ch3_btns), btn_dir_en, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ch3_btns), btn_open_drop, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ch3_btns), btn_rescan, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ch3_btns), btn_clear_mod, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ch3), ch3_btns, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(vbox), lbl_feedback, FALSE, FALSE, 2);
    gtk_widget_show_all(win);
    gtk_window_move(GTK_WINDOW(win), 110, 45);
    return win;
  }

  void ShowManageModelsDialog() {
    if (IsConfigLocked()) return;
    CreateManageModelsWindow(false);
  }

  void ShowLicensesDialog() {
    if (licenses_win_) {
      gtk_window_present(GTK_WINDOW(licenses_win_));
      return;
    }
    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Privacy Guarantee & Open-Source Notices");
    gtk_window_set_transient_for(GTK_WINDOW(win), ActiveTransientParent());
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 660, 520);
    gtk_style_context_add_class(gtk_widget_get_style_context(win), "modal-root");

    licenses_win_ = win;
    g_signal_connect(win, "destroy", G_CALLBACK(+[](GtkWidget *w, gpointer d) {
                       auto *self = static_cast<OpenAsrGtkApp *>(d);
                       if (self->licenses_win_ == w) self->licenses_win_ = nullptr;
                     }),
                     this);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(vbox, 18);
    gtk_widget_set_margin_end(vbox, 18);
    gtk_widget_set_margin_top(vbox, 16);
    gtk_widget_set_margin_bottom(vbox, 16);
    gtk_container_add(GTK_CONTAINER(win), vbox);

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *ht = gtk_label_new("Privacy Guarantee & Open-Source Notices");
    gtk_style_context_add_class(gtk_widget_get_style_context(ht), "title-main");
    GtkWidget *btn_close = gtk_button_new_with_label("Close");
    g_signal_connect_swapped(btn_close, "clicked", G_CALLBACK(gtk_widget_destroy), win);
    gtk_box_pack_start(GTK_BOX(hdr), ht, FALSE, FALSE, 0);
    GtkWidget *sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(hdr), sp, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hdr), btn_close, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), hdr, FALSE, FALSE, 0);

    GtkWidget *pcard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_style_context_add_class(gtk_widget_get_style_context(pcard), "card");
    GtkWidget *pt = gtk_label_new("100% On-Device Inference \xC2\xB7 Zero Cloud Upload");
    gtk_widget_set_halign(pt, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(pt), "strip-vad");
    GtkWidget *pd = gtk_label_new(
        "VoxNexus OpenASR processes all microphone PCM streams and WAV files strictly in local "
        "RAM using VoxNexus-sherpa-mnn (Apache-2.0) and Silero VAD (MIT). Zero audio waveforms, "
        "transcripts, or telemetry leave your machine. Outbound HTTPS is invoked solely when you "
        "explicitly trigger a Hugging Face download.");
    gtk_label_set_line_wrap(GTK_LABEL(pd), TRUE);
    gtk_label_set_xalign(GTK_LABEL(pd), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(pd), "subtitle-main");
    gtk_box_pack_start(GTK_BOX(pcard), pt, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pcard), pd, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), pcard, FALSE, FALSE, 0);

    GtkWidget *sc = gtk_scrolled_window_new(nullptr, nullptr);
    GtkWidget *tv = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(tv), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_WORD_CHAR);
    std::string notices_path = FindResource("THIRD_PARTY_NOTICES.txt");
    std::string notices = notices_path.empty()
                              ? "VoxNexus OpenASR (Apache-2.0) & Silero VAD (MIT)."
                              : ReadTextFile(notices_path);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv)), notices.c_str(), -1);
    gtk_container_add(GTK_CONTAINER(sc), tv);
    gtk_box_pack_start(GTK_BOX(vbox), sc, TRUE, TRUE, 0);

    gtk_widget_show_all(win);
  }

  // Pump GTK + X11 events and capture crisp PNG via gdk_pixbuf_get_from_window
  static void PumpUiMs(int duration_ms) {
    double deadline = MonotonicMs() + static_cast<double>(duration_ms);
    while (MonotonicMs() < deadline) {
      while (gtk_events_pending()) {
        gtk_main_iteration_do(FALSE);
      }
      gdk_display_sync(gdk_display_get_default());
      usleep(10000);
    }
    while (gtk_events_pending()) {
      gtk_main_iteration_do(FALSE);
    }
    gdk_display_sync(gdk_display_get_default());
  }

  static bool CaptureWindowPng(GtkWidget *widget, const std::string &out_path) {
    if (!widget || out_path.empty()) return false;
    MkdirRecursive(DirName(out_path));
    gtk_widget_queue_draw(widget);
    PumpUiMs(220);

    GtkAllocation alloc;
    gtk_widget_get_allocation(widget, &alloc);
    int w = std::max(alloc.width, 100);
    int h = std::max(alloc.height, 100);

    GdkPixbuf *pixbuf = nullptr;
    GdkWindow *gdk_win = gtk_widget_get_window(widget);
    if (gdk_win) {
      w = gdk_window_get_width(gdk_win);
      h = gdk_window_get_height(gdk_win);
      pixbuf = gdk_pixbuf_get_from_window(gdk_win, 0, 0, w, h);
    }

    // Fallback to Cairo offscreen surface if GdkWindow capture failed or returned all-zero pixels
    bool need_fallback = (pixbuf == nullptr);
    if (pixbuf) {
      const guchar *px = gdk_pixbuf_get_pixels(pixbuf);
      int rowstride = gdk_pixbuf_get_rowstride(pixbuf);
      int nch = gdk_pixbuf_get_n_channels(pixbuf);
      long non_black = 0;
      for (int y = 0; y < h; y += 8) {
        for (int x = 0; x < w; x += 8) {
          const guchar *p = px + y * rowstride + x * nch;
          if (p[0] > 5 || p[1] > 5 || p[2] > 5) ++non_black;
        }
      }
      if (non_black < 20) {
        g_object_unref(pixbuf);
        pixbuf = nullptr;
        need_fallback = true;
      }
    }

    if (need_fallback) {
      cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
      cairo_t *cr = cairo_create(surf);
      gtk_widget_draw(widget, cr);
      cairo_destroy(cr);
      pixbuf = gdk_pixbuf_get_from_surface(surf, 0, 0, w, h);
      cairo_surface_destroy(surf);
    }

    if (!pixbuf) return false;
    GError *err = nullptr;
    gboolean ok = gdk_pixbuf_save(pixbuf, out_path.c_str(), "png", &err, nullptr);
    if (err) g_error_free(err);
    g_object_unref(pixbuf);
    return ok == TRUE;
  }

  // CLI Headless/Xvfb Automation & E2E Report Writer
  void RunCliAutomation() {
    PumpUiMs(120);
    bool is_pss = true;
    RecordUiBaselineIfUnloaded(ReadLinuxMemoryMb(&is_pss));

    std::string msg;
    if (!cli_.import_zip_zh.empty()) {
      if (!ImportZipForLang(AsrLang::kZh, cli_.import_zip_zh, &msg)) {
        fprintf(stderr, "[autorun] ZH import error: %s\n", msg.c_str());
        exit_code_ = 2;
      }
    }
    if (!cli_.import_zip_en.empty()) {
      if (!ImportZipForLang(AsrLang::kEn, cli_.import_zip_en, &msg)) {
        fprintf(stderr, "[autorun] EN import error: %s\n", msg.c_str());
        exit_code_ = 2;
      }
    }
    RefreshSystemMemorySnapshot();
    RefreshUiControls();
    PumpUiMs(120);

    if (!cli_.screenshot_models.empty()) {
      GtkWidget *mwin = CreateManageModelsWindow(true);
      PumpUiMs(260);
      if (!CaptureWindowPng(mwin, cli_.screenshot_models)) {
        fprintf(stderr, "[autorun] Failed capturing models screenshot: %s\n",
                cli_.screenshot_models.c_str());
        exit_code_ = 3;
      }
      gtk_widget_destroy(mwin);
      PumpUiMs(120);
    }

    struct CaseSpec {
      const char *id;
      AsrLang lang;
      AsrMode mode;
      const char *sample;
    };
    const std::vector<CaseSpec> all_specs = {
        {"zh-stream", AsrLang::kZh, AsrMode::kStreaming, "sample_zh_16k.wav"},
        {"zh-offline", AsrLang::kZh, AsrMode::kOffline, "sample_zh_16k.wav"},
        {"en-stream", AsrLang::kEn, AsrMode::kStreaming, "sample_en_16k.wav"},
        {"en-offline", AsrLang::kEn, AsrMode::kOffline, "sample_en_16k.wav"},
    };

    std::vector<CaseResult> results;
    bool all_passed = (exit_code_ == 0);

    if (cli_.autorun == "thread-sweep") {
      const int sweep_threads[3] = {2, 4, 1};
      selected_lang_ = AsrLang::kZh;
      selected_mode_ = AsrMode::kStreaming;
      std::string wav = FindResource("sample_zh_16k.wav");
      ModelStatus st = QueryModelStatus(AsrLang::kZh);
      for (int t : sweep_threads) {
        num_threads_ = t;
        ResetRunTelemetryForConfigChange();
        RefreshUiControls();
        PumpUiMs(60);

        std::string txt, err;
        TelemetrySnapshot tel;
        bool ok = !wav.empty() &&
                  ExecuteWavInference(AsrLang::kZh, AsrMode::kStreaming, num_threads_, wav, &txt, &tel, &err);
        bool case_pass = ok && !TrimString(txt).empty() && st.has_license && st.has_notice;
        if (!case_pass) all_passed = false;
        if (ok) {
          ApplyResultToUi(txt, tel, "Stream \xC2\xB7 sample_zh_16k.wav",
                          "Streaming complete \xC2\xB7 sample_zh_16k.wav", true);
          PumpUiMs(120);
        }
        CaseResult cr;
        cr.case_id = "zh-stream-" + std::to_string(t) + "T";
        cr.language = "zh";
        cr.mode = "streaming";
        cr.transcript = txt;
        cr.telemetry = telemetry_;
        cr.license_present = st.has_license;
        cr.notice_present = st.has_notice;
        cr.passed = case_pass;
        results.push_back(cr);
      }
    } else if (!cli_.autorun.empty()) {
      for (const auto &sp : all_specs) {
        if (cli_.autorun != "all" && cli_.autorun != sp.id) continue;

        if (selected_lang_ != sp.lang) {
          selected_lang_ = sp.lang;
          ResetRunTelemetryForConfigChange();
        }
        selected_mode_ = sp.mode;
        RefreshUiControls();

        std::string wav = FindResource(sp.sample);
        std::string txt, err;
        TelemetrySnapshot tel;
        bool ok = !wav.empty() &&
                  ExecuteWavInference(sp.lang, sp.mode, num_threads_, wav, &txt, &tel, &err);

        ModelStatus st = QueryModelStatus(sp.lang);
        bool non_empty = !TrimString(txt).empty();
        bool case_pass = ok && non_empty && st.has_license && st.has_notice;
        if (!case_pass) all_passed = false;

        if (ok) {
          std::string tag = std::string(sp.mode == AsrMode::kStreaming ? "Stream \xC2\xB7 "
                                                                       : "Offline \xC2\xB7 ") +
                            sp.sample;
          std::string prefix = std::string(sp.mode == AsrMode::kStreaming
                                               ? "Streaming complete \xC2\xB7 "
                                               : "Offline complete \xC2\xB7 ") +
                               sp.sample;
          ApplyResultToUi(txt, tel, tag, prefix, true);
          PumpUiMs(200);

          if (std::string(sp.id) == "zh-stream" && !cli_.screenshot_zh.empty()) {
            CaptureWindowPng(main_win_, cli_.screenshot_zh);
          }
          if (std::string(sp.id) == "en-stream" && !cli_.screenshot_en.empty()) {
            CaptureWindowPng(main_win_, cli_.screenshot_en);
          }
        } else {
          fprintf(stderr, "[autorun] Case %s failed: %s\n", sp.id, err.c_str());
        }

        CaseResult cr;
        cr.case_id = sp.id;
        cr.language = (sp.lang == AsrLang::kZh) ? "zh" : "en";
        cr.mode = (sp.mode == AsrMode::kStreaming) ? "streaming" : "offline";
        cr.transcript = txt;
        cr.telemetry = telemetry_;
        cr.license_present = st.has_license;
        cr.notice_present = st.has_notice;
        cr.passed = case_pass;
        results.push_back(cr);
      }
    }

    if (!cli_.screenshot_main.empty()) {
      if (!CaptureWindowPng(main_win_, cli_.screenshot_main)) {
        fprintf(stderr, "[autorun] Failed capturing main screenshot: %s\n",
                cli_.screenshot_main.c_str());
        all_passed = false;
      }
    }

    if (!cli_.report_json.empty()) {
      WriteReportJson(cli_.report_json, results, all_passed);
    }

    if (!all_passed && exit_code_ == 0) {
      exit_code_ = 1;
    }
    gtk_main_quit();
  }

  void WriteReportJson(const std::string &path,
                       const std::vector<CaseResult> &results,
                       bool all_passed) const {
    MkdirRecursive(DirName(path));
    std::ofstream out(path, std::ios::trunc);
    if (!out.is_open()) return;

#if defined(__aarch64__) || defined(_M_ARM64)
    const char *arch = "linux-arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    const char *arch = "linux-x64";
#else
    const char *arch = "linux";
#endif

    out << std::fixed << std::setprecision(4);
    out << "{\n"
        << "  \"appName\": \"VoxNexus OpenASR\",\n"
        << "  \"version\": \"" << kAppVersion << "\",\n"
        << "  \"platform\": \"" << arch << "\",\n"
        << "  \"threads\": " << num_threads_ << ",\n"
        << "  \"generatedAtIso8601\": \"" << Iso8601UtcNow() << "\",\n"
        << "  \"allPassed\": " << (all_passed ? "true" : "false") << ",\n"
        << "  \"cases\": {\n";
    for (size_t i = 0; i < results.size(); ++i) {
      const auto &r = results[i];
      out << "    \"" << r.case_id << "\": {\n"
          << "      \"caseId\": \"" << r.case_id << "\",\n"
          << "      \"language\": \"" << r.language << "\",\n"
          << "      \"mode\": \"" << r.mode << "\",\n"
          << "      \"status\": \"" << (r.passed ? "PASS" : "FAIL") << "\",\n"
          << "      \"audioDurationSec\": " << r.telemetry.audio_sec << ",\n"
          << "      \"coldLoadMs\": " << r.telemetry.cold_load_ms << ",\n"
          << "      \"firstTokenMs\": " << r.telemetry.first_token_ms << ",\n"
          << "      \"decodeMs\": " << r.telemetry.decode_ms << ",\n"
          << "      \"rtf\": " << r.telemetry.rtf << ",\n"
          << "      \"asrMemAvgMb\": " << r.telemetry.asr_mem_avg_mb << ",\n"
          << "      \"asrMemPeakMb\": " << r.telemetry.asr_mem_peak_mb << ",\n"
          << "      \"uiShellMb\": " << r.telemetry.ui_shell_mb << ",\n"
          << "      \"memoryPssMb\": " << r.telemetry.total_proc_mb << ",\n"
          << "      \"memoryMetric\": \"" << (r.telemetry.mem_is_pss ? "Pss" : "VmRSS") << "\",\n"
          << "      \"asrCpuAvgPct\": " << r.telemetry.asr_cpu_avg_pct << ",\n"
          << "      \"asrCpuPeakPct\": " << r.telemetry.asr_cpu_peak_pct << ",\n"
          << "      \"sysCpuOtherPct\": " << r.telemetry.sys_cpu_other_pct << ",\n"
          << "      \"sysLogicalCores\": " << r.telemetry.sys_logical_cores << ",\n"
          << "      \"sysMemUsedGb\": " << r.telemetry.sys_mem_used_gb << ",\n"
          << "      \"sysMemTotalGb\": " << r.telemetry.sys_mem_total_gb << ",\n"
          << "      \"cpuPercent\": " << r.telemetry.cpu_percent << ",\n"
          << "      \"vadSegments\": " << r.telemetry.vad_segments << ",\n"
          << "      \"licensePresent\": " << (r.license_present ? "true" : "false") << ",\n"
          << "      \"noticePresent\": " << (r.notice_present ? "true" : "false") << ",\n"
          << "      \"transcript\": \"" << JsonEscape(r.transcript) << "\"\n"
          << "    }" << (i + 1 < results.size() ? "," : "") << "\n";
    }
    out << "  }\n}\n";
  }

 private:
  CliOptions cli_;
  std::string exe_dir_;
  std::vector<std::string> resource_dirs_;
  std::string model_root_;

  AsrLang selected_lang_ = AsrLang::kZh;
  AsrMode selected_mode_ = AsrMode::kStreaming;
  int num_threads_ = 2;
  int exit_code_ = 0;

  std::mutex engine_mu_;
  const SherpaMnnOnlineRecognizer *recognizer_ = nullptr;
  const SherpaMnnVoiceActivityDetector *stream_vad_ = nullptr;
  AsrLang loaded_lang_ = AsrLang::kZh;
  int loaded_threads_ = 0;
  std::string loaded_dir_;
  std::string vad_path_;
  double last_cold_load_ms_ = 0.0;
  bool mnn_pool_warmed_ = false;

  std::atomic<bool> engine_loaded_{false};
  std::atomic<double> ui_shell_mb_{0.0};
  std::atomic<bool> busy_{false};
  std::atomic<bool> mic_running_{false};
  std::atomic<bool> shutting_down_{false};
  pid_t mic_pid_ = -1;
  int mic_pipe_fd_ = -1;
  std::thread mic_thread_;
  std::string current_transcript_;

  TelemetrySnapshot telemetry_;
  guint sys_timer_id_ = 0;
  uint64_t prev_host_busy_ticks_ = 0;
  uint64_t prev_host_total_ticks_ = 0;
  uint64_t prev_monotonic_ns_ = 0;
  uint64_t prev_proc_cpu_ns_ = 0;
  double latest_sys_cpu_other_pct_ = 0.0;

  // GTK Widgets
  GtkWidget *main_win_ = nullptr;
  GtkWidget *models_win_ = nullptr;
  GtkWidget *licenses_win_ = nullptr;
  GtkWidget *lbl_model_badge_ = nullptr;
  GtkWidget *btn_models_ = nullptr;
  GtkWidget *btn_lang_zh_ = nullptr;
  GtkWidget *btn_lang_en_ = nullptr;
  GtkWidget *btn_mode_stream_ = nullptr;
  GtkWidget *btn_mode_offline_ = nullptr;
  GtkWidget *lbl_cpu_caption_ = nullptr;
  GtkWidget *btn_threads_[3] = {nullptr, nullptr, nullptr};
  GtkWidget *btn_live_mic_ = nullptr;
  GtkWidget *btn_sample_ = nullptr;
  GtkWidget *btn_wav_ = nullptr;
  MetricCardWidgets card_rtf_;
  MetricCardWidgets card_lat_;
  MetricCardWidgets card_mem_;
  MetricCardWidgets card_cpu_;
  GtkWidget *lbl_tx_source_ = nullptr;
  GtkWidget *txt_view_ = nullptr;
  GtkWidget *lbl_footer_left_ = nullptr;
};

CliOptions ParseArgs(int argc, char **argv) {
  CliOptions opt;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto next = [&]() -> std::string {
      return (i + 1 < argc) ? std::string(argv[++i]) : std::string();
    };
    if (a == "--import-zip-zh") {
      opt.import_zip_zh = next();
    } else if (a == "--import-zip-en") {
      opt.import_zip_en = next();
    } else if (a == "--autorun") {
      opt.autorun = next();
    } else if (a == "--report") {
      opt.report_json = next();
    } else if (a == "--screenshot-main") {
      opt.screenshot_main = next();
    } else if (a == "--screenshot-zh") {
      opt.screenshot_zh = next();
    } else if (a == "--screenshot-en") {
      opt.screenshot_en = next();
    } else if (a == "--screenshot-models") {
      opt.screenshot_models = next();
    } else if (a == "--threads") {
      opt.threads = atoi(next().c_str());
    } else if (a == "--help" || a == "-h") {
      printf(
          "VoxNexus OpenASR v%s (Linux GTK3 Native Desktop App)\n"
          "Usage: voxnexus-openasr [options]\n"
          "  --import-zip-zh <path>     Import Chinese MNN model .zip archive\n"
          "  --import-zip-en <path>     Import English MNN model .zip archive\n"
          "  --threads <1|2|4>          Set MNN CPU thread count (default: 2)\n"
          "  --autorun <all|zh-stream|zh-offline|en-stream|en-offline>\n"
          "  --report <json_path>       Write E2E telemetry JSON report\n"
          "  --screenshot-main <png>    Save rendered main window PNG\n"
          "  --screenshot-zh <png>      Save rendered ZH streaming PNG\n"
          "  --screenshot-en <png>      Save rendered EN streaming PNG\n"
          "  --screenshot-models <png>  Save rendered Manage Models dialog PNG\n",
          kAppVersion);
      exit(0);
    }
  }
  return opt;
}

}  // namespace

int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);
  CliOptions cli = ParseArgs(argc, argv);
  gtk_init(&argc, &argv);
  OpenAsrGtkApp app(cli);
  app.BuildUi();
  gtk_main();
  return app.exit_code();
}
