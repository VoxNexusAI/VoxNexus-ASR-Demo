// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define PSAPI_VERSION 2

#include <windows.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <objidl.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winhttp.h>
#include <gdiplus.h>

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <functional>
#include <iomanip>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "miniz_tinf.h"
#include "sherpa-mnn/c-api/c-api.h"

namespace {

constexpr const char *kAppVersion = "0.1.0";
constexpr const char *kMnnVersion = "3.6.2";
constexpr const wchar_t *kHfOrgUrlW = L"https://huggingface.co/voxnexusai";
constexpr const wchar_t *kHfZhZipUrlW =
    L"https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1/resolve/main/VoxNexus-ASR-zh-mnn.zip";
constexpr const wchar_t *kHfEnZipUrlW =
    L"https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1/resolve/main/VoxNexus-ASR-en-mnn.zip";
constexpr const wchar_t *kCommercialUrlW = L"https://voxnexus.ai/community-license/register";

constexpr UINT WM_VN_UI_TASK = WM_APP + 10;
constexpr UINT_PTR TIMER_AUTORUN = 1001;
constexpr UINT_PTR TIMER_SYS_TELEM = 1002;
constexpr UINT_PTR TIMER_INIT_PRELOAD = 1003;

enum class AsrLang { kZh = 0, kEn = 1 };
enum class AsrMode { kStreaming = 0, kOffline = 1 };

int GetWinLogicalCores() {
  SYSTEM_INFO si;
  memset(&si, 0, sizeof(si));
  GetSystemInfo(&si);
  return (si.dwNumberOfProcessors > 0) ? static_cast<int>(si.dwNumberOfProcessors) : 1;
}

uint64_t MonotonicNs() {
  static uint64_t freq = []() -> uint64_t {
    LARGE_INTEGER f;
    if (QueryPerformanceFrequency(&f) && f.QuadPart > 0) {
      return static_cast<uint64_t>(f.QuadPart);
    }
    return 1000000ULL;
  }();
  LARGE_INTEGER counter;
  QueryPerformanceCounter(&counter);
  uint64_t c = static_cast<uint64_t>(counter.QuadPart);
  return (c / freq) * 1000000000ULL + ((c % freq) * 1000000000ULL) / freq;
}

double MonotonicMs() {
  return static_cast<double>(MonotonicNs()) * 1e-6;
}

uint64_t ProcessCpuTimeNs() {
  FILETIME ft_create, ft_exit, ft_kernel, ft_user;
  if (!GetProcessTimes(GetCurrentProcess(), &ft_create, &ft_exit, &ft_kernel, &ft_user)) {
    return 0;
  }
  ULARGE_INTEGER k, u;
  k.LowPart = ft_kernel.dwLowDateTime;
  k.HighPart = ft_kernel.dwHighDateTime;
  u.LowPart = ft_user.dwLowDateTime;
  u.HighPart = ft_user.dwHighDateTime;
  // FILETIME ticks are 100-nanosecond intervals
  return (k.QuadPart + u.QuadPart) * 100ULL;
}

void ReadWinHostCpuTicks(uint64_t *out_busy, uint64_t *out_total) {
  if (out_busy) *out_busy = 0;
  if (out_total) *out_total = 0;
  FILETIME ft_idle, ft_kernel, ft_user;
  if (!GetSystemTimes(&ft_idle, &ft_kernel, &ft_user)) return;
  ULARGE_INTEGER id, k, u;
  id.LowPart = ft_idle.dwLowDateTime;
  id.HighPart = ft_idle.dwHighDateTime;
  k.LowPart = ft_kernel.dwLowDateTime;
  k.HighPart = ft_kernel.dwHighDateTime;
  u.LowPart = ft_user.dwLowDateTime;
  u.HighPart = ft_user.dwHighDateTime;
  // On Win32, kernelTime includes idleTime
  uint64_t total = k.QuadPart + u.QuadPart;
  uint64_t busy = (total >= id.QuadPart) ? (total - id.QuadPart) : 0ULL;
  if (out_busy) *out_busy = busy;
  if (out_total) *out_total = total;
}

void ReadWinSystemMemoryGb(double *out_used_gb, double *out_total_gb) {
  if (out_used_gb) *out_used_gb = 0.0;
  if (out_total_gb) *out_total_gb = 0.0;
  MEMORYSTATUSEX ms;
  memset(&ms, 0, sizeof(ms));
  ms.dwLength = sizeof(ms);
  if (!GlobalMemoryStatusEx(&ms)) return;
  constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
  uint64_t used = (ms.ullTotalPhys >= ms.ullAvailPhys) ? (ms.ullTotalPhys - ms.ullAvailPhys) : 0ULL;
  if (out_total_gb) *out_total_gb = static_cast<double>(ms.ullTotalPhys) / kGiB;
  if (out_used_gb) *out_used_gb = static_cast<double>(used) / kGiB;
}

void ReadWinRawProcessMemMb(double *out_priv_mb, double *out_ws_mb) {
  if (out_priv_mb) *out_priv_mb = 0.0;
  if (out_ws_mb) *out_ws_mb = 0.0;
  PROCESS_MEMORY_COUNTERS_EX pmc;
  memset(&pmc, 0, sizeof(pmc));
  pmc.cb = sizeof(pmc);
  if (K32GetProcessMemoryInfo(GetCurrentProcess(),
                              reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc),
                              sizeof(pmc))) {
    constexpr double kMiB = 1024.0 * 1024.0;
    if (out_priv_mb) *out_priv_mb = static_cast<double>(pmc.PrivateUsage) / kMiB;
    if (out_ws_mb) *out_ws_mb = static_cast<double>(pmc.WorkingSetSize) / kMiB;
  }
}

struct TelemetrySnapshot {
  double cold_load_ms = 0.0;
  double first_token_ms = 0.0;
  double decode_ms = 0.0;
  double audio_sec = 0.0;
  double rtf = 0.0;

  // ASR-isolated Memory (excludes Win32 GDI+ UI shell & OS RAM)
  double asr_mem_current_mb = 0.0;
  double asr_mem_avg_mb = 0.0;
  double asr_mem_peak_mb = 0.0;
  double ui_shell_mb = 0.0;
  double mem_ws_mb = 0.0;

  // ASR-isolated CPU (0-100% normalized to total logical cores)
  double asr_cpu_current_pct = 0.0;
  double asr_cpu_avg_pct = 0.0;
  double asr_cpu_peak_pct = 0.0;
  double cpu_percent = 0.0;

  // System-wide Load (excluding ASR inference)
  double sys_cpu_other_pct = 0.0;
  int sys_logical_cores = GetWinLogicalCores();
  double sys_mem_used_gb = 0.0;
  double sys_mem_total_gb = 0.0;

  int vad_segments = 0;
  bool has_run = false;
  bool last_run_was_file = false;
};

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
      : n_cores_(static_cast<double>(std::max(1, GetWinLogicalCores()))),
        start_wall_ns_(MonotonicNs()),
        start_proc_cpu_ns_(ProcessCpuTimeNs()),
        win_start_wall_ns_(start_wall_ns_),
        win_start_proc_cpu_ns_(start_proc_cpu_ns_),
        mem_sum_mb_(initial_asr_mem_mb),
        mem_peak_mb_(initial_asr_mem_mb) {
    ReadWinHostCpuTicks(&start_host_busy_, &start_host_total_);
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
    ReadWinHostCpuTicks(&hb1, &ht1);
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
  std::string dir_utf8;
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

std::wstring Utf8ToWide(const std::string &s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  if (n <= 0) return std::wstring();
  std::wstring out(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
  return out;
}

std::string WideToUtf8(const std::wstring &w) {
  if (w.empty()) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                              nullptr, 0, nullptr, nullptr);
  if (n <= 0) return std::string();
  std::string out(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                      &out[0], n, nullptr, nullptr);
  return out;
}

std::string Iso8601UtcNow() {
  SYSTEMTIME st;
  GetSystemTime(&st);
  char buf[64];
  snprintf(buf, sizeof(buf), "%04u-%02u-%02uT%02u:%02u:%02uZ",
           st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  return std::string(buf);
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

std::string BaseName(const std::string &p) {
  size_t pos = p.find_last_of("/\\");
  return (pos == std::string::npos) ? p : p.substr(pos + 1);
}

std::string DirName(const std::string &p) {
  size_t pos = p.find_last_of("/\\");
  return (pos == std::string::npos) ? "." : p.substr(0, pos);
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

bool FileExistsUtf8(const std::string &path) {
  if (path.empty()) return false;
  std::wstring wp = Utf8ToWide(path);
  WIN32_FILE_ATTRIBUTE_DATA fad;
  if (!GetFileAttributesExW(wp.c_str(), GetFileExInfoStandard, &fad)) return false;
  if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
  uint64_t sz = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
  return sz > 0;
}

int64_t FileSizeUtf8(const std::string &path) {
  std::wstring wp = Utf8ToWide(path);
  WIN32_FILE_ATTRIBUTE_DATA fad;
  if (!GetFileAttributesExW(wp.c_str(), GetFileExInfoStandard, &fad)) return 0;
  if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
  return static_cast<int64_t>((static_cast<uint64_t>(fad.nFileSizeHigh) << 32) |
                              fad.nFileSizeLow);
}

bool MkdirRecursiveUtf8(const std::string &dir_utf8) {
  if (dir_utf8.empty()) return false;
  std::wstring w = Utf8ToWide(dir_utf8);
  for (wchar_t &c : w) {
    if (c == L'/') c = L'\\';
  }
  while (w.size() > 1 && w.back() == L'\\' && !(w.size() == 3 && w[1] == L':')) {
    w.pop_back();
  }
  for (size_t i = 1; i < w.size(); ++i) {
    if (w[i] == L'\\') {
      if (i == 2 && w[1] == L':') continue;
      std::wstring sub = w.substr(0, i);
      CreateDirectoryW(sub.c_str(), nullptr);
    }
  }
  if (CreateDirectoryW(w.c_str(), nullptr)) return true;
  DWORD err = GetLastError();
  return err == ERROR_ALREADY_EXISTS;
}

bool CopyFileUtf8(const std::string &src, const std::string &dst) {
  if (src == dst) return true;
  std::wstring ws = Utf8ToWide(src);
  std::wstring wd = Utf8ToWide(dst);
  return CopyFileW(ws.c_str(), wd.c_str(), FALSE) != 0;
}

std::string ReadTextFileUtf8(const std::string &path) {
  std::wstring wp = Utf8ToWide(path);
  FILE *fp = _wfopen(wp.c_str(), L"rb");
  if (!fp) return "";
  fseek(fp, 0, SEEK_END);
  long sz = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  if (sz <= 0) {
    fclose(fp);
    return "";
  }
  std::string out(static_cast<size_t>(sz), '\0');
  size_t nr = fread(&out[0], 1, static_cast<size_t>(sz), fp);
  out.resize(nr);
  fclose(fp);
  return out;
}

bool WriteTextFileUtf8(const std::string &path, const std::string &content) {
  MkdirRecursiveUtf8(DirName(path));
  std::wstring wp = Utf8ToWide(path);
  FILE *fp = _wfopen(wp.c_str(), L"wb");
  if (!fp) return false;
  size_t nw = fwrite(content.data(), 1, content.size(), fp);
  fclose(fp);
  return nw == content.size();
}

bool LoadWavMono16kUtf8(const std::string &path, std::vector<float> *out_samples, std::string *err) {
  out_samples->clear();
  std::wstring wp = Utf8ToWide(path);
  FILE *fp = _wfopen(wp.c_str(), L"rb");
  if (!fp) {
    if (err) *err = "Cannot open WAV file: " + path;
    return false;
  }
  _fseeki64(fp, 0, SEEK_END);
  int64_t sz = _ftelli64(fp);
  _fseeki64(fp, 0, SEEK_SET);
  if (sz < 44) {
    fclose(fp);
    if (err) *err = "WAV file too small.";
    return false;
  }
  std::vector<uint8_t> buf(static_cast<size_t>(sz));
  if (fread(buf.data(), 1, buf.size(), fp) != buf.size()) {
    fclose(fp);
    if (err) *err = "Failed reading WAV bytes.";
    return false;
  }
  fclose(fp);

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
    if (err) *err = "Invalid RIFF/WAVE header.";
    return false;
  }

  uint16_t audio_fmt = 0, channels = 0, bits_per_sample = 0;
  uint32_t sample_rate = 0;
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
    if (err) *err = "Missing fmt/data chunk in WAV.";
    return false;
  }
  if (!((audio_fmt == 1 && bits_per_sample == 16) ||
        (audio_fmt == 3 && bits_per_sample == 32))) {
    if (err) *err = "Unsupported WAV format (expected 16-bit PCM or 32-bit float).";
    return false;
  }

  size_t bps = bits_per_sample / 8;
  size_t stride = bps * channels;
  size_t frames = data_bytes / stride;
  if (frames == 0) {
    if (err) *err = "WAV contains zero samples.";
    return false;
  }

  std::vector<float> mono(frames, 0.0f);
  for (size_t i = 0; i < frames; ++i) {
    float sum = 0.0f;
    for (uint16_t ch = 0; ch < channels; ++ch) {
      const uint8_t *sp = data_ptr + i * stride + ch * bps;
      if (audio_fmt == 1) {
        int16_t s = static_cast<int16_t>(static_cast<uint16_t>(sp[0]) |
                                         (static_cast<uint16_t>(sp[1]) << 8));
        sum += static_cast<float>(s) / 32768.0f;
      } else {
        float fv = 0.0f;
        memcpy(&fv, sp, sizeof(float));
        sum += fv;
      }
    }
    mono[i] = sum / static_cast<float>(channels);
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

/* =========================================================================
 * GDI+ Drawing & PNG Export Helpers
 * ========================================================================= */

void AddRoundRect(Gdiplus::GraphicsPath *path, float x, float y, float w, float h, float r) {
  float d = r * 2.0f;
  if (d > w) d = w;
  if (d > h) d = h;
  path->Reset();
  if (d <= 0.5f) {
    path->AddRectangle(Gdiplus::RectF(x, y, w, h));
    return;
  }
  path->AddArc(x, y, d, d, 180.0f, 90.0f);
  path->AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
  path->AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
  path->AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
  path->CloseFigure();
}

void FillRoundRect(Gdiplus::Graphics &g, float x, float y, float w, float h, float r,
                   Gdiplus::Color fill, Gdiplus::Color border, float border_w = 1.0f) {
  Gdiplus::GraphicsPath path;
  AddRoundRect(&path, x, y, w, h, r);
  Gdiplus::SolidBrush br(fill);
  g.FillPath(&br, &path);
  if (border.GetAlpha() > 0 && border_w > 0.0f) {
    Gdiplus::Pen pen(border, border_w);
    g.DrawPath(&pen, &path);
  }
}

void FillGradRoundRect(Gdiplus::Graphics &g, float x, float y, float w, float h, float r,
                       Gdiplus::Color c1, Gdiplus::Color c2, Gdiplus::Color border) {
  Gdiplus::GraphicsPath path;
  AddRoundRect(&path, x, y, w, h, r);
  Gdiplus::LinearGradientBrush br(
      Gdiplus::PointF(x, y), Gdiplus::PointF(x + w, y), c1, c2);
  g.FillPath(&br, &path);
  if (border.GetAlpha() > 0) {
    Gdiplus::Pen pen(border, 1.0f);
    g.DrawPath(&pen, &path);
  }
}

void DrawFitStringLeft(Gdiplus::Graphics &g,
                       const std::wstring &txt,
                       const Gdiplus::FontFamily *fam,
                       float base_px,
                       float min_px,
                       int style,
                       const Gdiplus::RectF &rc,
                       const Gdiplus::Brush *brush) {
  if (txt.empty() || !fam || !brush) return;
  Gdiplus::StringFormat sf;
  sf.SetAlignment(Gdiplus::StringAlignmentNear);
  sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
  sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
  sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

  float sz = base_px;
  while (sz > min_px) {
    Gdiplus::Font test_font(fam, sz, style, Gdiplus::UnitPixel);
    Gdiplus::RectF bound;
    g.MeasureString(txt.c_str(), -1, &test_font, Gdiplus::PointF(0.0f, 0.0f), &bound);
    if (bound.Width <= rc.Width + 2.0f) {
      g.DrawString(txt.c_str(), -1, &test_font, rc, &sf, brush);
      return;
    }
    sz -= 0.5f;
  }
  Gdiplus::Font min_font(fam, min_px, style, Gdiplus::UnitPixel);
  g.DrawString(txt.c_str(), -1, &min_font, rc, &sf, brush);
}

std::unique_ptr<Gdiplus::FontFamily> PickFontFamily(const std::vector<const wchar_t *> &names,
                                                    bool monospace) {
  for (const wchar_t *nm : names) {
    auto fam = std::make_unique<Gdiplus::FontFamily>(nm);
    if (fam->IsAvailable()) return fam;
  }
  if (monospace) {
    return std::unique_ptr<Gdiplus::FontFamily>(Gdiplus::FontFamily::GenericMonospace()->Clone());
  }
  return std::unique_ptr<Gdiplus::FontFamily>(Gdiplus::FontFamily::GenericSansSerif()->Clone());
}

bool GetPngEncoderClsid(CLSID *out_clsid) {
  UINT num = 0, size = 0;
  Gdiplus::GetImageEncodersSize(&num, &size);
  if (size == 0) return false;
  std::vector<uint8_t> buf(size);
  auto *info = reinterpret_cast<Gdiplus::ImageCodecInfo *>(buf.data());
  Gdiplus::GetImageEncoders(num, size, info);
  for (UINT i = 0; i < num; ++i) {
    if (info[i].MimeType && wcscmp(info[i].MimeType, L"image/png") == 0) {
      *out_clsid = info[i].Clsid;
      return true;
    }
  }
  return false;
}

bool SaveBitmapPngUtf8(Gdiplus::Bitmap *bmp, const std::string &path_utf8) {
  if (!bmp || path_utf8.empty()) return false;
  MkdirRecursiveUtf8(DirName(path_utf8));
  CLSID clsid;
  if (!GetPngEncoderClsid(&clsid)) return false;
  std::wstring wp = Utf8ToWide(path_utf8);
  return bmp->Save(wp.c_str(), &clsid, nullptr) == Gdiplus::Ok;
}

/* =========================================================================
 * WinHTTP HTTPS Gated Model Downloader (Follows HF CDN Redirects Safely)
 * ========================================================================= */

bool WinHttpDownloadGatedZip(const std::wstring &initial_url,
                             const std::string &bearer_token,
                             const std::string &dest_file_utf8,
                             int *out_http_status,
                             std::string *err_msg) {
  if (out_http_status) *out_http_status = 0;
  HINTERNET hSession = WinHttpOpen(L"VoxNexus-OpenASR/0.1.0 (Win32)",
                                   WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                   WINHTTP_NO_PROXY_NAME,
                                   WINHTTP_NO_PROXY_BYPASS, 0);
  if (!hSession) {
    if (err_msg) *err_msg = "WinHttpOpen failed.";
    return false;
  }

  std::wstring cur_url = initial_url;
  bool send_auth = true;
  bool ok = false;

  for (int hop = 0; hop < 6; ++hop) {
    URL_COMPONENTS uc;
    memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    wchar_t host_buf[512] = {0};
    wchar_t path_buf[2048] = {0};
    uc.lpszHostName = host_buf;
    uc.dwHostNameLength = 512;
    uc.lpszUrlPath = path_buf;
    uc.dwUrlPathLength = 2048;

    if (!WinHttpCrackUrl(cur_url.c_str(), 0, 0, &uc)) {
      if (err_msg) *err_msg = "Invalid download URL.";
      break;
    }

    HINTERNET hConnect = WinHttpConnect(hSession, host_buf, uc.nPort, 0);
    if (!hConnect) {
      if (err_msg) *err_msg = "WinHttpConnect failed.";
      break;
    }

    DWORD req_flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect, L"GET", path_buf, nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, req_flags);
    if (!hRequest) {
      WinHttpCloseHandle(hConnect);
      if (err_msg) *err_msg = "WinHttpOpenRequest failed.";
      break;
    }

    DWORD disable_redir = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_DISABLE_FEATURE,
                     &disable_redir, sizeof(disable_redir));

    if (send_auth && !bearer_token.empty()) {
      std::wstring auth_hdr = L"Authorization: Bearer " + Utf8ToWide(bearer_token) + L"\r\n";
      WinHttpAddRequestHeaders(hRequest, auth_hdr.c_str(), static_cast<DWORD>(-1),
                               WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(hRequest, nullptr)) {
      WinHttpCloseHandle(hRequest);
      WinHttpCloseHandle(hConnect);
      if (err_msg) *err_msg = "HTTPS connection to Hugging Face failed.";
      break;
    }

    DWORD status_code = 0;
    DWORD sc_size = sizeof(status_code);
    WinHttpQueryHeaders(hRequest,
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX,
                        &status_code, &sc_size, WINHTTP_NO_HEADER_INDEX);
    if (out_http_status) *out_http_status = static_cast<int>(status_code);

    if (status_code == 301 || status_code == 302 || status_code == 303 ||
        status_code == 307 || status_code == 308) {
      DWORD loc_bytes = 0;
      WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                          nullptr, &loc_bytes, WINHTTP_NO_HEADER_INDEX);
      if (loc_bytes == 0) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        if (err_msg) *err_msg = "Redirect missing Location header.";
        break;
      }
      std::wstring loc(loc_bytes / sizeof(wchar_t) + 1, L'\0');
      if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                               &loc[0], &loc_bytes, WINHTTP_NO_HEADER_INDEX)) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        if (err_msg) *err_msg = "Failed reading redirect Location.";
        break;
      }
      loc.resize(wcslen(loc.c_str()));
      WinHttpCloseHandle(hRequest);
      WinHttpCloseHandle(hConnect);

      if (!loc.empty() && loc[0] == L'/') {
        cur_url = std::wstring(L"https://") + host_buf + loc;
      } else {
        cur_url = loc;
        // Strip HF Bearer header when redirected onto signed CDN host
        if (cur_url.find(L"://huggingface.co/") == std::wstring::npos) {
          send_auth = false;
        }
      }
      continue;
    }

    if (status_code != 200) {
      WinHttpCloseHandle(hRequest);
      WinHttpCloseHandle(hConnect);
      if (err_msg) {
        std::ostringstream oss;
        oss << "HTTP " << status_code;
        *err_msg = oss.str();
      }
      break;
    }

    std::wstring wdst = Utf8ToWide(dest_file_utf8);
    FILE *fp = _wfopen(wdst.c_str(), L"wb");
    if (!fp) {
      WinHttpCloseHandle(hRequest);
      WinHttpCloseHandle(hConnect);
      if (err_msg) *err_msg = "Cannot open temporary file for download.";
      break;
    }

    uint8_t chunk[65536];
    bool write_ok = true;
    for (;;) {
      DWORD avail = 0;
      if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
        write_ok = false;
        break;
      }
      if (avail == 0) break;
      while (avail > 0) {
        DWORD to_read = std::min<DWORD>(avail, sizeof(chunk));
        DWORD got = 0;
        if (!WinHttpReadData(hRequest, chunk, to_read, &got) || got == 0) {
          write_ok = false;
          break;
        }
        if (fwrite(chunk, 1, got, fp) != got) {
          write_ok = false;
          break;
        }
        avail -= got;
      }
      if (!write_ok) break;
    }

    fclose(fp);
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    if (!write_ok) {
      if (err_msg) *err_msg = "Interrupted while streaming response bytes.";
      break;
    }
    ok = true;
    break;
  }

  WinHttpCloseHandle(hSession);
  return ok;
}

/* =========================================================================
 * Main Win32 + GDI+ Application Class
 * ========================================================================= */

struct HitTarget {
  int id;
  Gdiplus::RectF rect;
};

enum MainHitId {
  HIT_NONE = 0,
  HIT_MANAGE_MODELS,
  HIT_LICENSES,
  HIT_LANG_ZH,
  HIT_LANG_EN,
  HIT_MODE_STREAM,
  HIT_MODE_OFFLINE,
  HIT_THREAD_1,
  HIT_THREAD_2,
  HIT_THREAD_4,
  HIT_LIVE_MIC,
  HIT_SAMPLE,
  HIT_SELECT_WAV,
  HIT_COPY,
  HIT_CLEAR
};

enum ModalHitId {
  MHIT_NONE = 0,
  MHIT_DONE,
  MHIT_OPEN_HF,
  MHIT_OPEN_COMM,
  MHIT_ZIP_ZH,
  MHIT_ZIP_EN,
  MHIT_TOKEN_BOX,
  MHIT_PASTE_TOK,
  MHIT_DL_ZH,
  MHIT_DL_EN,
  MHIT_DIR_ZH,
  MHIT_DIR_EN,
  MHIT_OPEN_DROP,
  MHIT_RESCAN,
  MHIT_CLEAR_MODELS
};

struct WinMemBreakdown {
  double asr_mb = 0.0;
  double ui_shell_mb = 0.0;
  double total_metric_mb = 0.0;
  double ws_mb = 0.0;
  bool is_loaded = false;
};

class OpenAsrWinApp {
 public:
  explicit OpenAsrWinApp(HINSTANCE hInst, const CliOptions &cli)
      : hinst_(hInst), cli_(cli), num_threads_(cli.threads) {
    if (num_threads_ != 1 && num_threads_ != 2 && num_threads_ != 4) {
      num_threads_ = 2;
    }
    ResolvePaths();
    MkdirRecursiveUtf8(ModelDir(AsrLang::kZh));
    MkdirRecursiveUtf8(ModelDir(AsrLang::kEn));

    ui_font_ = PickFontFamily(
        {L"Microsoft YaHei UI", L"Microsoft YaHei", L"Noto Sans CJK SC",
         L"Noto Sans CJK", L"WenQuanYi Micro Hei", L"Segoe UI", L"DejaVu Sans"},
        false);
    mono_font_ = PickFontFamily(
        {L"Consolas", L"JetBrains Mono", L"DejaVu Sans Mono",
         L"Liberation Mono", L"Courier New"},
        true);

    std::string logo_path = FindResource("voxnexus-logo-dark.png");
    if (!logo_path.empty()) {
      std::wstring wlogo = Utf8ToWide(logo_path);
      logo_bmp_.reset(Gdiplus::Bitmap::FromFile(wlogo.c_str()));
      if (logo_bmp_ && logo_bmp_->GetLastStatus() != Gdiplus::Ok) {
        logo_bmp_.reset();
      }
    }

    telemetry_.sys_logical_cores = GetWinLogicalCores();
    ReadWinHostCpuTicks(&prev_host_busy_ticks_, &prev_host_total_ticks_);
    prev_monotonic_ns_ = MonotonicNs();
    prev_proc_cpu_ns_ = ProcessCpuTimeNs();
    double used_gb = 0.0, total_gb = 0.0;
    ReadWinSystemMemoryGb(&used_gb, &total_gb);
    telemetry_.sys_mem_used_gb = used_gb;
    telemetry_.sys_mem_total_gb = total_gb;
  }

  ~OpenAsrWinApp() {
    StopLiveMic();
    TeardownEngine();
  }

  bool CreateMainWindow(int nCmdShow) {
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &OpenAsrWinApp::MainWndProc;
    wc.hInstance = hinst_;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"VoxNexusOpenASRMainWnd";
    RegisterClassExW(&wc);

    WNDCLASSEXW mwc = wc;
    mwc.lpfnWndProc = &OpenAsrWinApp::ModalWndProc;
    mwc.lpszClassName = L"VoxNexusOpenASRModalWnd";
    RegisterClassExW(&mwc);

    RECT rc = {0, 0, 920, 660};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&rc, style, FALSE);

    hwnd_main_ = CreateWindowExW(
        0, L"VoxNexusOpenASRMainWnd", L"VoxNexus OpenASR", style,
        40, 30, rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hinst_, this);
    if (!hwnd_main_) return false;

    ShowWindow(hwnd_main_, nCmdShow);
    UpdateWindow(hwnd_main_);

    // Calibrate process memory metric & GDI+ UI shell baseline after initial paint
    CalibrateMemoryMetricAndBaseline();
    RefreshSystemMemorySnapshot();
    InvalidateRect(hwnd_main_, nullptr, FALSE);

    SetTimer(hwnd_main_, TIMER_SYS_TELEM, 1000, nullptr);

    bool has_cli_automation =
        !cli_.import_zip_zh.empty() || !cli_.import_zip_en.empty() ||
        !cli_.autorun.empty() || !cli_.screenshot_main.empty() ||
        !cli_.screenshot_models.empty();
    if (has_cli_automation) {
      SetTimer(hwnd_main_, TIMER_AUTORUN, 180, nullptr);
    } else {
      SetTimer(hwnd_main_, TIMER_INIT_PRELOAD, 150, nullptr);
    }
    return true;
  }

  int exit_code() const { return exit_code_; }

 private:
  bool IsConfigLocked() const {
    return mic_running_.load() || busy_.load();
  }

  HWND ActiveOwnerHwnd() const {
    if (hwnd_modal_ && IsWindow(hwnd_modal_)) return hwnd_modal_;
    return hwnd_main_;
  }

  void CalibrateMemoryMetricAndBaseline() {
    double priv_mb = 0.0, ws_mb = 0.0;
    ReadWinRawProcessMemMb(&priv_mb, &ws_mb);
    if (!mem_metric_calibrated_.exchange(true)) {
      // Prefer PrivateUsage when realistic; fall back to WorkingSetSize if Wine
      // reserves large virtual address commit in PrivateUsage.
      use_private_usage_.store(priv_mb > 1.0 && ws_mb > 0.0 && priv_mb <= ws_mb * 2.2);
    }
    double chosen = use_private_usage_.load() ? priv_mb : ws_mb;
    RecordUiBaselineIfUnloaded(chosen);
  }

  double ReadSelectedProcessMemMb(double *out_ws_mb) const {
    double priv_mb = 0.0, ws_mb = 0.0;
    ReadWinRawProcessMemMb(&priv_mb, &ws_mb);
    if (out_ws_mb) *out_ws_mb = ws_mb;
    if (use_private_usage_.load() && priv_mb > 0.0) {
      return priv_mb;
    }
    return ws_mb;
  }

  void RecordUiBaselineIfUnloaded(double proc_mb) {
    if (proc_mb <= 0.0 || engine_loaded_.load()) return;
    double cur = ui_shell_mb_.load();
    if (cur <= 0.0 || proc_mb < cur) {
      ui_shell_mb_.store(proc_mb);
    }
  }

  WinMemBreakdown CurrentMemoryBreakdown() const {
    double ws_mb = 0.0;
    double total = ReadSelectedProcessMemMb(&ws_mb);
    double base = ui_shell_mb_.load();
    if (!engine_loaded_.load()) {
      double shell = (base > 0.0) ? std::min(base, total) : total;
      return {0.0, shell, total, ws_mb, false};
    }
    double shell = (base > 0.0) ? std::min(base, total) : 0.0;
    double asr = std::max(0.0, total - shell);
    return {asr, shell, total, ws_mb, true};
  }

  void RefreshSystemMemorySnapshot() {
    WinMemBreakdown mem = CurrentMemoryBreakdown();
    double used_gb = 0.0, total_gb = 0.0;
    ReadWinSystemMemoryGb(&used_gb, &total_gb);
    telemetry_.asr_mem_current_mb = mem.asr_mb;
    telemetry_.ui_shell_mb = mem.ui_shell_mb;
    telemetry_.mem_ws_mb = mem.ws_mb;
    telemetry_.sys_mem_used_gb = std::max(0.0, used_gb - mem.asr_mb / 1024.0);
    telemetry_.sys_mem_total_gb = total_gb;
    telemetry_.sys_logical_cores = GetWinLogicalCores();
  }

  void PollSystemTelemetryTick() {
    const double n_cores = static_cast<double>(std::max(1, GetWinLogicalCores()));
    uint64_t hb = 0, ht = 0;
    ReadWinHostCpuTicks(&hb, &ht);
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
    if (hwnd_main_) {
      InvalidateRect(hwnd_main_, nullptr, FALSE);
    }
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
    tx_source_tag_ = "Idle";
    RefreshSystemMemorySnapshot();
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

  void PreloadActiveModelAsync() {
    if (IsConfigLocked()) return;
    ModelStatus st = QueryModelStatus(selected_lang_);
    if (!st.installed) {
      RefreshSystemMemorySnapshot();
      if (hwnd_main_) InvalidateRect(hwnd_main_, nullptr, FALSE);
      return;
    }
    AsrLang lang = selected_lang_;
    int threads = num_threads_;
    std::thread([this, lang, threads]() {
      std::string err;
      bool ok = EnsureEngineLoaded(lang, threads, &err);
      double load_ms = last_cold_load_ms_;
      PostUiTask([this, ok, lang, threads, load_ms, err]() {
        if (shutting_down_.load()) return;
        if (ok) {
          telemetry_.cold_load_ms = load_ms;
          RefreshSystemMemorySnapshot();
          if (!IsConfigLocked()) {
            char msg[160];
            snprintf(msg, sizeof(msg), "Loaded %s (%dT) in %.1f ms.",
                     lang == AsrLang::kZh ? "VoxNexus-ASR-zh-28M-v1" : "VoxNexus-ASR-en-24M-v1",
                     threads, load_ms);
            footer_status_ = msg;
          }
        } else if (!err.empty()) {
          footer_status_ = err;
        }
        if (hwnd_main_) InvalidateRect(hwnd_main_, nullptr, FALSE);
      });
    }).detach();
  }

  void ResolvePaths() {
    wchar_t mod_buf[2048] = {0};
    DWORD n = GetModuleFileNameW(nullptr, mod_buf, 2047);
    std::string exe_path = WideToUtf8(std::wstring(mod_buf, n));
    exe_dir_ = DirName(exe_path);

    wchar_t env_res[2048] = {0};
    if (GetEnvironmentVariableW(L"VOXNEXUS_RESOURCE_DIR", env_res, 2047) > 0) {
      resource_dirs_.push_back(WideToUtf8(env_res));
    }
    resource_dirs_.push_back(exe_dir_);
    resource_dirs_.push_back(exe_dir_ + "\\..\\macos\\VoxNexusOpenASR\\Resources");
    resource_dirs_.push_back(exe_dir_ + "\\..\\..\\macos\\VoxNexusOpenASR\\Resources");

    wchar_t env_mod[2048] = {0};
    if (GetEnvironmentVariableW(L"VOXNEXUS_MODEL_ROOT", env_mod, 2047) > 0) {
      model_root_ = WideToUtf8(env_mod);
    } else {
      wchar_t local_app[2048] = {0};
      if (GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, 2047) > 0) {
        model_root_ = WideToUtf8(local_app) + "\\VoxNexusOpenASR\\models";
      } else {
        model_root_ = exe_dir_ + "\\models";
      }
    }

    modal_feedback_ = "Local drop folder: " + model_root_ + "\\{zh,en}";
  }

  std::string FindResource(const std::string &name) const {
    const std::vector<std::string> rels = {
        name,
        "vad\\" + name,
        "samples\\" + name,
        "licenses\\" + name,
        "assets\\" + name,
    };
    for (const auto &base : resource_dirs_) {
      for (const auto &r : rels) {
        std::string full = base + "\\" + r;
        if (FileExistsUtf8(full)) return full;
      }
    }
    return "";
  }

  std::string ModelDir(AsrLang lang) const {
    return model_root_ + (lang == AsrLang::kZh ? "\\zh" : "\\en");
  }

  ModelStatus QueryModelStatus(AsrLang lang) const {
    ModelStatus st;
    st.dir_utf8 = ModelDir(lang);
    const char *core[4] = {"encoder.mnn", "decoder.mnn", "joiner.mnn", "tokens.txt"};
    bool all_ok = true;
    int64_t sum = 0;
    for (const char *f : core) {
      std::string p = st.dir_utf8 + "\\" + f;
      if (!FileExistsUtf8(p)) {
        all_ok = false;
      } else {
        sum += FileSizeUtf8(p);
      }
    }
    st.installed = all_ok;
    st.has_license = FileExistsUtf8(st.dir_utf8 + "\\LICENSE");
    st.has_notice = FileExistsUtf8(st.dir_utf8 + "\\NOTICE");
    if (st.has_license) sum += FileSizeUtf8(st.dir_utf8 + "\\LICENSE");
    if (st.has_notice) sum += FileSizeUtf8(st.dir_utf8 + "\\NOTICE");
    st.total_bytes = sum;
    return st;
  }

  void EnsureCompanionLegalFiles(AsrLang lang) {
    std::string dir = ModelDir(lang);
    MkdirRecursiveUtf8(dir);
    if (!FileExistsUtf8(dir + "\\LICENSE")) {
      std::string src = FindResource("MODEL_LICENSE_DEFAULT.txt");
      if (!src.empty()) CopyFileUtf8(src, dir + "\\LICENSE");
    }
    if (!FileExistsUtf8(dir + "\\NOTICE")) {
      std::string src = FindResource(lang == AsrLang::kZh ? "MODEL_NOTICE_ZH.txt"
                                                          : "MODEL_NOTICE_EN.txt");
      if (!src.empty()) CopyFileUtf8(src, dir + "\\NOTICE");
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

  bool ImportZipForLang(AsrLang lang, const std::string &zip_utf8, std::string *msg) {
    if (IsConfigLocked()) {
      if (msg) *msg = "Stop recording or wait for transcription to finish before modifying models.";
      return false;
    }
    std::string dst = ModelDir(lang);
    MkdirRecursiveUtf8(dst);
    char err_buf[512];
    int n = vn_extract_zip_utf8(zip_utf8.c_str(), dst.c_str(), err_buf, sizeof(err_buf));
    if (n < 0) {
      if (msg) *msg = std::string("ZIP extraction failed: ") + err_buf;
      return false;
    }
    EnsureCompanionLegalFiles(lang);
    ModelStatus st = QueryModelStatus(lang);
    if (!st.installed) {
      if (msg) *msg = "Archive extracted, but required .mnn or tokens.txt files are missing.";
      return false;
    }
    if (loaded_lang_ == lang) TeardownEngine();
    if (msg) {
      std::ostringstream oss;
      oss << "Installed " << (lang == AsrLang::kZh ? "ZH-28M" : "EN-24M")
          << " (" << std::fixed << std::setprecision(1)
          << (static_cast<double>(st.total_bytes) / (1024.0 * 1024.0)) << " MB)";
      *msg = oss.str();
    }
    return true;
  }

  bool ImportFolderForLang(AsrLang lang, const std::string &folder_utf8, std::string *msg) {
    if (IsConfigLocked()) {
      if (msg) *msg = "Stop recording or wait for transcription to finish before modifying models.";
      return false;
    }
    std::wstring pattern = Utf8ToWide(folder_utf8) + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
      if (msg) *msg = "Cannot open directory: " + folder_utf8;
      return false;
    }
    std::string dst = ModelDir(lang);
    MkdirRecursiveUtf8(dst);
    do {
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
      std::string name = WideToUtf8(fd.cFileName);
      std::string target = CanonicalModelFilename(name);
      if (!target.empty()) {
        CopyFileUtf8(folder_utf8 + "\\" + name, dst + "\\" + target);
      }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    ModelStatus st = QueryModelStatus(lang);
    if (!st.installed) {
      if (msg) *msg = "Selected folder is missing encoder.mnn, decoder.mnn, joiner.mnn, or tokens.txt.";
      return false;
    }
    EnsureCompanionLegalFiles(lang);
    if (loaded_lang_ == lang) TeardownEngine();
    if (msg) *msg = "Imported model files into " + dst;
    return true;
  }

  void ScanSingleDropSubdir(AsrLang lang) {
    std::string dir = ModelDir(lang);
    MkdirRecursiveUtf8(dir);
    std::wstring pattern = Utf8ToWide(dir) + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    std::vector<std::string> zips;
    do {
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
      std::string name = WideToUtf8(fd.cFileName);
      std::string lower = ToLowerAscii(name);
      if (lower.size() > 4 && lower.rfind(".zip") == lower.size() - 4 && lower[0] != '.') {
        zips.push_back(dir + "\\" + name);
        continue;
      }
      std::string canon = CanonicalModelFilename(name);
      if (!canon.empty() && canon != name) {
        CopyFileUtf8(dir + "\\" + name, dir + "\\" + canon);
      }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    for (const auto &zp : zips) {
      char err_buf[256];
      vn_extract_zip_utf8(zp.c_str(), dir.c_str(), err_buf, sizeof(err_buf));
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
    MkdirRecursiveUtf8(model_root_);
    std::wstring root_pat = Utf8ToWide(model_root_) + L"\\*.zip";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(root_pat.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
      do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::string name = WideToUtf8(fd.cFileName);
        std::string lower = ToLowerAscii(name);
        if (lower.empty() || lower[0] == '.') continue;
        std::string full = model_root_ + "\\" + name;
        char err_buf[256];
        if (lower.find("zh") != std::string::npos) {
          vn_extract_zip_utf8(full.c_str(), ModelDir(AsrLang::kZh).c_str(), err_buf, sizeof(err_buf));
        } else if (lower.find("en") != std::string::npos) {
          vn_extract_zip_utf8(full.c_str(), ModelDir(AsrLang::kEn).c_str(), err_buf, sizeof(err_buf));
        }
      } while (FindNextFileW(hFind, &fd));
      FindClose(hFind);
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
        DeleteFileW(Utf8ToWide(dir + "\\" + f).c_str());
      }
    }
    current_transcript_.clear();
    ResetRunTelemetryForConfigChange();
    telemetry_.cold_load_ms = 0.0;
    footer_status_ = "Cleared local ASR model weights.";
    if (out_msg) {
      *out_msg = "Cleared installed ASR weights from " + model_root_ + "\\{zh,en}.";
    }
    if (hwnd_main_) InvalidateRect(hwnd_main_, nullptr, FALSE);
    return true;
  }

  bool DownloadWithHfToken(AsrLang lang, const std::string &raw_token, std::string *msg) {
    if (IsConfigLocked()) {
      if (msg) *msg = "Stop recording or wait for transcription to finish before downloading models.";
      return false;
    }
    std::string tok = TrimString(raw_token);
    if (tok.empty()) {
      wchar_t env_tok[512] = {0};
      if (GetEnvironmentVariableW(L"HF_TOKEN", env_tok, 511) > 0) {
        tok = TrimString(WideToUtf8(env_tok));
      }
    }
    if (tok.empty()) {
      if (msg) {
        *msg = "Paste a Read-scoped Hugging Face token (hf_...) after unlocking gated access.";
      }
      return false;
    }

    std::string dst = ModelDir(lang);
    MkdirRecursiveUtf8(dst);
    std::string tmp_zip = dst + "\\.winhttp_bundle.zip";
    int http_code = 0;
    std::string dl_err;
    const wchar_t *url = (lang == AsrLang::kZh) ? kHfZhZipUrlW : kHfEnZipUrlW;

    bool ok = WinHttpDownloadGatedZip(url, tok, tmp_zip, &http_code, &dl_err);
    if (!ok) {
      DeleteFileW(Utf8ToWide(tmp_zip).c_str());
      if (http_code == 401 || http_code == 403) {
        if (msg) {
          std::ostringstream oss;
          oss << "HTTP " << http_code
              << " (Gated Repository): Unlock access on huggingface.co/voxnexusai and register "
                 "commercial use at voxnexus.ai/community-license/register.";
          *msg = oss.str();
        }
      } else {
        if (msg) *msg = "WinHTTP download failed: " + dl_err;
      }
      return false;
    }

    bool imp_ok = ImportZipForLang(lang, tmp_zip, msg);
    DeleteFileW(Utf8ToWide(tmp_zip).c_str());
    return imp_ok;
  }

  /* =======================================================================
   * Sherpa-MNN C API Engine + Silero VAD
   * ======================================================================= */

  bool EnsureEngineLoaded(AsrLang lang, int threads, std::string *err) {
    std::lock_guard<std::mutex> lk(engine_mu_);
    ModelStatus st = QueryModelStatus(lang);
    if (!st.installed) {
      if (err) {
        *err = std::string("Model weights not installed for ") +
               (lang == AsrLang::kZh ? "Chinese (ZH-28M)" : "English (EN-24M)") +
               ". Click 'Manage Models' to import the .zip bundle.";
      }
      return false;
    }

    if (recognizer_ && loaded_lang_ == lang && loaded_threads_ == threads &&
        loaded_dir_ == st.dir_utf8) {
      return true;
    }

    const bool was_unloaded = (recognizer_ == nullptr);
    TeardownEngineLocked();
    if (was_unloaded && ui_shell_mb_.load() <= 0.0) {
      CalibrateMemoryMetricAndBaseline();
    }

    std::string enc = st.dir_utf8 + "\\encoder.mnn";
    std::string dec = st.dir_utf8 + "\\decoder.mnn";
    std::string joi = st.dir_utf8 + "\\joiner.mnn";
    std::string tok = st.dir_utf8 + "\\tokens.txt";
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

    float penalty = vn_infer_blank_penalty_utf8(tok.c_str());
    if (penalty <= 0.0f && lang == AsrLang::kZh) penalty = 0.6f;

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
      if (err) *err = "SherpaMnnCreateOnlineRecognizer failed for " + st.dir_utf8;
      return false;
    }

    if (!vad_path_.empty()) {
      stream_vad_ = CreateSileroVad(vad_path_);
    }

    loaded_lang_ = lang;
    loaded_threads_ = threads;
    loaded_dir_ = st.dir_utf8;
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
    if (!EnsureEngineLoaded(lang, threads, err)) return false;

    std::vector<float> samples;
    if (!LoadWavMono16kUtf8(wav_path, &samples, err)) return false;

    std::lock_guard<std::mutex> lk(engine_mu_);
    const double audio_sec = static_cast<double>(samples.size()) / 16000.0;
    const double audio_ms = audio_sec * 1000.0;
    const std::vector<float> endpoint_tail_zeros(9600, 0.0f);
    const std::vector<float> final_tail_zeros(24000, 0.0f);

    WinMemBreakdown init_mem = CurrentMemoryBreakdown();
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

      const size_t chunk = 960;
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
        if (vad_det || vad_ep) has_speech_since_reset = true;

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

      WinMemBreakdown end_mem = CurrentMemoryBreakdown();
      PerfFinalizeResult stats = perf.Finalize(end_mem.asr_mb);
      double sys_used_gb = 0.0, sys_total_gb = 0.0;
      ReadWinSystemMemoryGb(&sys_used_gb, &sys_total_gb);

      out_tel->cold_load_ms = last_cold_load_ms_;
      out_tel->first_token_ms = (ttft_ms >= 0.0) ? ttft_ms : compute_ms;
      out_tel->decode_ms = compute_ms;
      out_tel->audio_sec = audio_sec;
      out_tel->rtf = (audio_ms > 0.0) ? (compute_ms / audio_ms) : 0.0;
      out_tel->asr_mem_current_mb = end_mem.asr_mb;
      out_tel->asr_mem_avg_mb = stats.mem_avg_mb;
      out_tel->asr_mem_peak_mb = stats.mem_peak_mb;
      out_tel->ui_shell_mb = end_mem.ui_shell_mb;
      out_tel->mem_ws_mb = end_mem.ws_mb;
      out_tel->asr_cpu_current_pct = stats.cpu_avg_pct;
      out_tel->asr_cpu_avg_pct = stats.cpu_avg_pct;
      out_tel->asr_cpu_peak_pct = stats.cpu_peak_pct;
      out_tel->cpu_percent = stats.cpu_avg_pct;
      out_tel->sys_cpu_other_pct =
          stats.has_sys_other ? stats.sys_other_cpu_pct : latest_sys_cpu_other_pct_;
      out_tel->sys_logical_cores = GetWinLogicalCores();
      out_tel->sys_mem_used_gb = std::max(0.0, sys_used_gb - end_mem.asr_mb / 1024.0);
      out_tel->sys_mem_total_gb = sys_total_gb;
      out_tel->vad_segments = std::max(vad_segs, out_text->empty() ? 0 : 1);
      out_tel->has_run = true;
      out_tel->last_run_was_file = true;
      return true;
    } else {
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
      if (segments.empty()) segments.push_back(samples);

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

      WinMemBreakdown end_mem = CurrentMemoryBreakdown();
      PerfFinalizeResult stats = perf.Finalize(end_mem.asr_mb);
      double sys_used_gb = 0.0, sys_total_gb = 0.0;
      ReadWinSystemMemoryGb(&sys_used_gb, &sys_total_gb);

      out_tel->cold_load_ms = last_cold_load_ms_;
      out_tel->first_token_ms = compute_ms;
      out_tel->decode_ms = compute_ms;
      out_tel->audio_sec = audio_sec;
      out_tel->rtf = (audio_ms > 0.0) ? (compute_ms / audio_ms) : 0.0;
      out_tel->asr_mem_current_mb = end_mem.asr_mb;
      out_tel->asr_mem_avg_mb = stats.mem_avg_mb;
      out_tel->asr_mem_peak_mb = stats.mem_peak_mb;
      out_tel->ui_shell_mb = end_mem.ui_shell_mb;
      out_tel->mem_ws_mb = end_mem.ws_mb;
      out_tel->asr_cpu_current_pct = stats.cpu_avg_pct;
      out_tel->asr_cpu_avg_pct = stats.cpu_avg_pct;
      out_tel->asr_cpu_peak_pct = stats.cpu_peak_pct;
      out_tel->cpu_percent = stats.cpu_avg_pct;
      out_tel->sys_cpu_other_pct =
          stats.has_sys_other ? stats.sys_other_cpu_pct : latest_sys_cpu_other_pct_;
      out_tel->sys_logical_cores = GetWinLogicalCores();
      out_tel->sys_mem_used_gb = std::max(0.0, sys_used_gb - end_mem.asr_mb / 1024.0);
      out_tel->sys_mem_total_gb = sys_total_gb;
      out_tel->vad_segments = std::max(vad_count, out_text->empty() ? 0 : 1);
      out_tel->has_run = true;
      out_tel->last_run_was_file = true;
      return true;
    }
  }

  /* =======================================================================
   * WinMM Live Microphone Capture (16 kHz 16-bit Mono, 60 ms Ring Buffers)
   * ======================================================================= */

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
      footer_status_ = err;
      InvalidateRect(hwnd_main_, nullptr, FALSE);
      ShowManageModelsWindow(false);
      return;
    }
    telemetry_.cold_load_ms = last_cold_load_ms_;

    WAVEFORMATEX wfx;
    memset(&wfx, 0, sizeof(wfx));
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 1;
    wfx.nSamplesPerSec = 16000;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = 2;
    wfx.nAvgBytesPerSec = 32000;

    mic_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HWAVEIN hwi = nullptr;
    MMRESULT mr = waveInOpen(&hwi, WAVE_MAPPER, &wfx,
                             reinterpret_cast<DWORD_PTR>(mic_event_),
                             0, CALLBACK_EVENT);
    if (mr != MMSYSERR_NOERROR || !hwi) {
      if (mic_event_) {
        CloseHandle(mic_event_);
        mic_event_ = nullptr;
      }
      footer_status_ = "No active Windows waveIn microphone device available.";
      InvalidateRect(hwnd_main_, nullptr, FALSE);
      return;
    }

    hwave_in_ = hwi;
    mic_running_.store(true);
    tx_source_tag_ = "Live Mic \xC2\xB7 WinMM 16kHz";
    footer_status_ = "Listening on 16 kHz mono microphone (60 ms chunks)...";
    InvalidateRect(hwnd_main_, nullptr, FALSE);

    AsrLang active_lang = selected_lang_;
    mic_thread_ = std::thread([this, active_lang]() {
      constexpr int kNumBufs = 4;
      constexpr int kChunkSamples = 960;
      std::vector<std::vector<int16_t>> bufs(kNumBufs, std::vector<int16_t>(kChunkSamples, 0));
      WAVEHDR hdrs[kNumBufs];
      memset(hdrs, 0, sizeof(hdrs));

      for (int i = 0; i < kNumBufs; ++i) {
        hdrs[i].lpData = reinterpret_cast<LPSTR>(bufs[i].data());
        hdrs[i].dwBufferLength = kChunkSamples * sizeof(int16_t);
        waveInPrepareHeader(hwave_in_, &hdrs[i], sizeof(WAVEHDR));
        waveInAddBuffer(hwave_in_, &hdrs[i], sizeof(WAVEHDR));
      }
      waveInStart(hwave_in_);

      const SherpaMnnOnlineStream *stream = nullptr;
      {
        std::lock_guard<std::mutex> lk(engine_mu_);
        if (recognizer_) {
          if (stream_vad_) SherpaMnnVoiceActivityDetectorReset(stream_vad_);
          stream = SherpaMnnCreateOnlineStream(recognizer_);
        }
      }

      const double n_cores = static_cast<double>(std::max(1, GetWinLogicalCores()));
      const std::vector<float> endpoint_tail_zeros(9600, 0.0f);
      const std::vector<float> final_tail_zeros(24000, 0.0f);
      std::vector<float> fchunk(kChunkSamples);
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

      WinMemBreakdown m0 = CurrentMemoryBreakdown();
      double mem_sum_mb = m0.asr_mb;
      int mem_count = 1;
      double mem_peak_mb = m0.asr_mb;

      while (mic_running_.load()) {
        WaitForSingleObject(mic_event_, 80);
        for (int i = 0; i < kNumBufs && mic_running_.load(); ++i) {
          if ((hdrs[i].dwFlags & WHDR_DONE) == 0) continue;
          size_t nsamp = hdrs[i].dwBytesRecorded / sizeof(int16_t);
          if (nsamp > 0) {
            const int16_t *src = reinterpret_cast<const int16_t *>(hdrs[i].lpData);
            for (size_t k = 0; k < nsamp; ++k) {
              fchunk[k] = static_cast<float>(src[k]) / 32768.0f;
            }
            double w0 = MonotonicMs();
            {
              std::lock_guard<std::mutex> lk(engine_mu_);
              if (!recognizer_ || !stream) {
                mic_running_.store(false);
                break;
              }
              bool vad_det = false;
              bool vad_ep = false;
              if (stream_vad_) {
                SherpaMnnVoiceActivityDetectorAcceptWaveform(
                    stream_vad_, fchunk.data(), static_cast<int32_t>(nsamp));
                vad_det = SherpaMnnVoiceActivityDetectorDetected(stream_vad_) != 0;
                while (SherpaMnnVoiceActivityDetectorEmpty(stream_vad_) == 0) {
                  const SherpaMnnSpeechSegment *seg =
                      SherpaMnnVoiceActivityDetectorFront(stream_vad_);
                  if (seg) SherpaMnnDestroySpeechSegment(seg);
                  SherpaMnnVoiceActivityDetectorPop(stream_vad_);
                  vad_ep = true;
                  ++vad_segs;
                }
              }
              if (vad_det || vad_ep) has_speech_since_reset = true;

              SherpaMnnOnlineStreamAcceptWaveform(
                  stream, 16000, fchunk.data(), static_cast<int32_t>(nsamp));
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

              WinMemBreakdown mem = CurrentMemoryBreakdown();
              mem_sum_mb += mem.asr_mb;
              ++mem_count;
              if (mem.asr_mb > mem_peak_mb) mem_peak_mb = mem.asr_mb;
              double avg_mem = mem_sum_mb / static_cast<double>(std::max(1, mem_count));
              double peak_mem = std::max(mem_peak_mb, avg_mem);

              double sys_used_gb = 0.0, sys_total_gb = 0.0;
              ReadWinSystemMemoryGb(&sys_used_gb, &sys_total_gb);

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
              snap.mem_ws_mb = mem.ws_mb;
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

              PostUiTask([this, cur_txt, snap]() {
                if (shutting_down_.load() || !mic_running_.load()) return;
                current_transcript_ = cur_txt;
                ApplyIncomingTelemetry(snap);
                char foot[160];
                snprintf(foot, sizeof(foot),
                         "Listening on Live Microphone (%.1f s captured) ...", snap.audio_sec);
                footer_status_ = foot;
                if (hwnd_main_) InvalidateRect(hwnd_main_, nullptr, FALSE);
              });
            }
          }

          if (mic_running_.load()) {
            hdrs[i].dwFlags &= ~WHDR_DONE;
            waveInAddBuffer(hwave_in_, &hdrs[i], sizeof(WAVEHDR));
          }
        }
      }

      waveInReset(hwave_in_);
      for (int i = 0; i < kNumBufs; ++i) {
        waveInUnprepareHeader(hwave_in_, &hdrs[i], sizeof(WAVEHDR));
      }
      waveInClose(hwave_in_);
      hwave_in_ = nullptr;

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
            WinMemBreakdown mem = CurrentMemoryBreakdown();
            mem_sum_mb += mem.asr_mb;
            ++mem_count;
            if (mem.asr_mb > mem_peak_mb) mem_peak_mb = mem.asr_mb;
            double avg_mem = mem_sum_mb / static_cast<double>(std::max(1, mem_count));
            double peak_mem = std::max(mem_peak_mb, avg_mem);
            double sys_used_gb = 0.0, sys_total_gb = 0.0;
            ReadWinSystemMemoryGb(&sys_used_gb, &sys_total_gb);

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
            final_snap.mem_ws_mb = mem.ws_mb;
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
        PostUiTask([this, final_txt, final_snap]() {
          if (shutting_down_.load()) return;
          current_transcript_ = final_txt;
          ApplyIncomingTelemetry(final_snap);
          char foot[180];
          snprintf(foot, sizeof(foot),
                   "Microphone stopped (%.2f s audio, RTF %.4f).",
                   final_snap.audio_sec, final_snap.rtf);
          footer_status_ = foot;
          if (hwnd_main_) InvalidateRect(hwnd_main_, nullptr, FALSE);
        });
      }
    });
  }

  void StopLiveMic() {
    if (!mic_running_.exchange(false)) return;
    if (mic_event_) SetEvent(mic_event_);
    if (mic_thread_.joinable()) mic_thread_.join();
    if (mic_event_) {
      CloseHandle(mic_event_);
      mic_event_ = nullptr;
    }
    telemetry_.asr_cpu_current_pct = 0.0;
    footer_status_ = "Live microphone stopped.";
    if (hwnd_main_ && !shutting_down_.load()) {
      InvalidateRect(hwnd_main_, nullptr, FALSE);
    }
  }

  void PostUiTask(std::function<void()> fn) {
    if (!hwnd_main_ || shutting_down_.load()) return;
    auto *heap_fn = new std::function<void()>(std::move(fn));
    PostMessageW(hwnd_main_, WM_VN_UI_TASK, 0, reinterpret_cast<LPARAM>(heap_fn));
  }

  /* =======================================================================
   * Interactive Actions
   * ======================================================================= */

  void RunBundledSampleAsync() {
    if (IsConfigLocked()) return;
    std::string wav = FindResource(selected_lang_ == AsrLang::kZh ? "sample_zh_16k.wav"
                                                                  : "sample_en_16k.wav");
    if (wav.empty()) {
      footer_status_ = "Bundled sample WAV not found in samples\\ folder.";
      InvalidateRect(hwnd_main_, nullptr, FALSE);
      return;
    }
    RunWavFileAsync(wav);
  }

  void PickAndRunWavFile() {
    if (IsConfigLocked()) return;
    wchar_t file_buf[2048] = {0};
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = ActiveOwnerHwnd();
    ofn.lpstrFilter = L"WAV Audio Files (*.wav)\0*.wav\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = 2047;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
      RunWavFileAsync(WideToUtf8(file_buf));
    }
  }

  void RunWavFileAsync(const std::string &wav_path) {
    if (IsConfigLocked()) return;
    if (!QueryModelStatus(selected_lang_).installed) {
      footer_status_ = "Model weights not installed yet. Opening Manage Models...";
      InvalidateRect(hwnd_main_, nullptr, FALSE);
      ShowManageModelsWindow(false);
      return;
    }

    busy_.store(true);
    AsrLang lang = selected_lang_;
    AsrMode mode = selected_mode_;
    int threads = num_threads_;
    std::string bname = BaseName(wav_path);
    tx_source_tag_ =
        std::string(mode == AsrMode::kStreaming ? "Stream \xC2\xB7 " : "Offline \xC2\xB7 ") + bname;
    footer_status_ = "Running local MNN inference on " + bname + " ...";
    InvalidateRect(hwnd_main_, nullptr, FALSE);

    std::thread([this, lang, mode, threads, wav_path, bname]() {
      std::string txt, err;
      TelemetrySnapshot tel;
      bool ok = ExecuteWavInference(lang, mode, threads, wav_path, &txt, &tel, &err);
      PostUiTask([this, ok, mode, bname, txt, tel, err]() {
        if (shutting_down_.load()) return;
        busy_.store(false);
        if (!ok) {
          footer_status_ = err;
        } else {
          ApplyInferenceOutcome(mode, bname, txt, tel);
        }
        InvalidateRect(hwnd_main_, nullptr, FALSE);
      });
    }).detach();
  }

  void ApplyInferenceOutcome(AsrMode mode,
                             const std::string &bname,
                             const std::string &txt,
                             const TelemetrySnapshot &tel) {
    current_transcript_ = txt;
    ApplyIncomingTelemetry(tel);
    tx_source_tag_ =
        std::string(mode == AsrMode::kStreaming ? "Stream \xC2\xB7 " : "Offline \xC2\xB7 ") + bname;
    double disp_lat = (mode == AsrMode::kStreaming) ? telemetry_.first_token_ms : telemetry_.decode_ms;
    char foot[256];
    snprintf(foot, sizeof(foot),
             "%s complete \xC2\xB7 %s \xC2\xB7 RTF %.4f \xC2\xB7 %s %.1f ms",
             mode == AsrMode::kStreaming ? "Streaming" : "Offline",
             bname.c_str(), telemetry_.rtf,
             mode == AsrMode::kStreaming ? "TTFT" : "Decode",
             disp_lat);
    footer_status_ = foot;
  }

  void CopyTranscriptToClipboard() {
    if (current_transcript_.empty()) return;
    std::wstring w = Utf8ToWide(current_transcript_);
    if (!OpenClipboard(ActiveOwnerHwnd())) return;
    EmptyClipboard();
    size_t bytes = (w.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
      void *ptr = GlobalLock(hMem);
      if (ptr) {
        memcpy(ptr, w.c_str(), bytes);
        GlobalUnlock(hMem);
        SetClipboardData(CF_UNICODETEXT, hMem);
      }
    }
    CloseClipboard();
    footer_status_ = "Copied transcript to Windows clipboard.";
    InvalidateRect(hwnd_main_, nullptr, FALSE);
  }

  std::string ReadClipboardTextUtf8() {
    std::string res;
    if (!OpenClipboard(ActiveOwnerHwnd())) return res;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
      const wchar_t *p = static_cast<const wchar_t *>(GlobalLock(hData));
      if (p) {
        res = TrimString(WideToUtf8(p));
        GlobalUnlock(hData);
      }
    }
    CloseClipboard();
    return res;
  }

  /* =======================================================================
   * GDI+ Offscreen Renderers (Main 920x660 & Manage Models 720x640)
   * ======================================================================= */

  std::unique_ptr<Gdiplus::Bitmap> RenderMainBitmap(int w, int h) {
    auto bmp = std::make_unique<Gdiplus::Bitmap>(w, h, PixelFormat32bppARGB);
    Gdiplus::Graphics g(bmp.get());
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    const Gdiplus::Color c_bg(255, 11, 18, 32);
    const Gdiplus::Color c_card(255, 19, 29, 48);
    const Gdiplus::Color c_elev(255, 25, 38, 62);
    const Gdiplus::Color c_elev_hov(255, 34, 52, 84);
    const Gdiplus::Color c_border(255, 43, 61, 94);
    const Gdiplus::Color c_text(255, 244, 247, 252);
    const Gdiplus::Color c_sub(255, 162, 178, 204);
    const Gdiplus::Color c_dim_txt(130, 162, 178, 204);
    const Gdiplus::Color c_cyan(255, 9, 213, 238);
    const Gdiplus::Color c_blue(255, 59, 130, 246);
    const Gdiplus::Color c_green(255, 16, 185, 129);
    const Gdiplus::Color c_amber(255, 245, 158, 11);
    const Gdiplus::Color c_violet(255, 139, 92, 246);

    g.Clear(c_bg);
    main_hits_.clear();

    const bool locked = IsConfigLocked();
    const bool is_stream = (selected_mode_ == AsrMode::kStreaming);
    const bool is_mic = mic_running_.load();

    Gdiplus::Font f_sub(ui_font_.get(), 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font f_btn(ui_font_.get(), 12.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font f_cap(ui_font_.get(), 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font f_tx(ui_font_.get(), 16.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font f_mono_lg(mono_font_.get(), 20.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font f_mono_sm(mono_font_.get(), 11.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font f_mono_b(mono_font_.get(), 11.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font f_badge(mono_font_.get(), 9.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush br_text(c_text);
    Gdiplus::SolidBrush br_sub(c_sub);
    Gdiplus::SolidBrush br_dim(c_dim_txt);
    Gdiplus::SolidBrush br_cyan(c_cyan);
    Gdiplus::SolidBrush br_amber(c_amber);
    Gdiplus::SolidBrush br_dark(Gdiplus::Color(255, 8, 16, 30));

    Gdiplus::StringFormat sf_center;
    sf_center.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf_center.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf_center.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::StringFormat sf_left;
    sf_left.SetAlignment(Gdiplus::StringAlignmentNear);
    sf_left.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf_left.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sf_left.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

    Gdiplus::StringFormat sf_right;
    sf_right.SetAlignment(Gdiplus::StringAlignmentFar);
    sf_right.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf_right.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    // 1. Header Bar
    float hx = 20.0f;
    if (logo_bmp_ && logo_bmp_->GetHeight() > 0) {
      float lh = 28.0f;
      float lw = lh * static_cast<float>(logo_bmp_->GetWidth()) /
                 static_cast<float>(logo_bmp_->GetHeight());
      g.DrawImage(logo_bmp_.get(), Gdiplus::RectF(hx, 18.0f, lw, lh));
      hx += lw + 10.0f;
    }

    Gdiplus::Font f_hdr_title(ui_font_.get(), 17.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    g.DrawString(L"VoxNexus OpenASR", -1, &f_hdr_title, Gdiplus::PointF(hx, 13.5f), &br_text);
    Gdiplus::RectF title_meas;
    g.MeasureString(L"VoxNexus OpenASR", -1, &f_hdr_title, Gdiplus::PointF(0.0f, 0.0f), &title_meas);

    std::wstring ver_w = Utf8ToWide(std::string("v") + kAppVersion + " \xC2\xB7 MNN " + kMnnVersion);
    Gdiplus::RectF ver_meas;
    g.MeasureString(ver_w.c_str(), -1, &f_mono_b, Gdiplus::PointF(0.0f, 0.0f), &ver_meas);
    float ver_x = hx + title_meas.Width + 6.0f;
    float ver_w_px = std::max(126.0f, ver_meas.Width + 16.0f);
    Gdiplus::RectF ver_rc(ver_x, 14.5f, ver_w_px, 22.5f);
    FillRoundRect(g, ver_rc.X, ver_rc.Y, ver_rc.Width, ver_rc.Height, 11.0f,
                  Gdiplus::Color(255, 17, 36, 62), Gdiplus::Color(255, 30, 64, 102));
    g.DrawString(ver_w.c_str(), -1, &f_mono_b, ver_rc, &sf_center, &br_cyan);

    std::wstring sub_w = Utf8ToWide("100% On-Device Streaming & Offline ASR \xC2\xB7 Silero VAD");
    g.DrawString(sub_w.c_str(), -1, &f_sub, Gdiplus::PointF(hx, 38.0f), &br_sub);

    // Right Header Controls
    Gdiplus::RectF legal_meas;
    g.MeasureString(L"Licenses & Privacy", -1, &f_btn, Gdiplus::PointF(0.0f, 0.0f), &legal_meas);
    float legal_w = std::max(146.0f, legal_meas.Width + 20.0f);
    Gdiplus::RectF rc_legal(w - 20.0f - legal_w, 17.0f, legal_w, 32.0f);
    FillRoundRect(g, rc_legal.X, rc_legal.Y, rc_legal.Width, rc_legal.Height, 8.0f,
                  hover_main_ == HIT_LICENSES ? c_elev_hov : c_elev, c_border);
    g.DrawString(L"Licenses & Privacy", -1, &f_btn, rc_legal, &sf_center, &br_sub);
    main_hits_.push_back({HIT_LICENSES, rc_legal});

    Gdiplus::RectF mod_meas;
    g.MeasureString(L"Manage Models", -1, &f_btn, Gdiplus::PointF(0.0f, 0.0f), &mod_meas);
    float mod_w = std::max(132.0f, mod_meas.Width + 20.0f);
    Gdiplus::RectF rc_models(rc_legal.X - 8.0f - mod_w, 17.0f, mod_w, 32.0f);
    FillRoundRect(g, rc_models.X, rc_models.Y, rc_models.Width, rc_models.Height, 8.0f,
                  locked ? Gdiplus::Color(150, 19, 29, 48)
                         : (hover_main_ == HIT_MANAGE_MODELS ? c_elev_hov : c_elev),
                  c_border);
    g.DrawString(L"Manage Models", -1, &f_btn, rc_models, &sf_center, locked ? &br_dim : &br_text);
    if (!locked) {
      main_hits_.push_back({HIT_MANAGE_MODELS, rc_models});
    }

    ModelStatus zh_st = QueryModelStatus(AsrLang::kZh);
    ModelStatus en_st = QueryModelStatus(AsrLang::kEn);
    ModelStatus active_st = (selected_lang_ == AsrLang::kZh) ? zh_st : en_st;

    std::wstring btxt = active_st.installed
        ? Utf8ToWide(selected_lang_ == AsrLang::kZh
                         ? "\xE2\x97\x8F Ready \xC2\xB7 ZH 28M"
                         : "\xE2\x97\x8F Ready \xC2\xB7 EN 24M")
        : Utf8ToWide("\xE2\x97\x8F Not Installed");
    Gdiplus::Font f_pill(ui_font_.get(), 11.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::RectF badge_meas;
    g.MeasureString(btxt.c_str(), -1, &f_pill, Gdiplus::PointF(0.0f, 0.0f), &badge_meas);
    float badge_w = std::max(134.0f, badge_meas.Width + 20.0f);
    Gdiplus::RectF rc_badge(rc_models.X - 8.0f - badge_w, 19.0f, badge_w, 28.0f);
    if (active_st.installed) {
      FillRoundRect(g, rc_badge.X, rc_badge.Y, rc_badge.Width, rc_badge.Height, 14.0f,
                    Gdiplus::Color(255, 13, 46, 42), c_green);
      Gdiplus::SolidBrush br_g(Gdiplus::Color(255, 52, 211, 153));
      g.DrawString(btxt.c_str(), -1, &f_pill, rc_badge, &sf_center, &br_g);
    } else {
      FillRoundRect(g, rc_badge.X, rc_badge.Y, rc_badge.Width, rc_badge.Height, 14.0f,
                    Gdiplus::Color(255, 46, 34, 16), c_amber);
      Gdiplus::SolidBrush br_a(Gdiplus::Color(255, 251, 191, 36));
      g.DrawString(btxt.c_str(), -1, &f_pill, rc_badge, &sf_center, &br_a);
    }

    // 2. Language, Mode & Threads Card (Option B Lock visual dimming)
    float cy = 64.0f;
    FillRoundRect(g, 20.0f, cy, w - 40.0f, 94.0f, 11.0f, c_card, c_border);

    float half_w = (w - 40.0f - 28.0f - 10.0f) * 0.5f;
    Gdiplus::RectF rc_zh(34.0f, cy + 11.0f, half_w, 33.0f);
    Gdiplus::RectF rc_en(34.0f + half_w + 10.0f, cy + 11.0f, half_w, 33.0f);

    BYTE ctrl_alpha = locked ? 120 : 255;
    if (selected_lang_ == AsrLang::kZh) {
      FillGradRoundRect(g, rc_zh.X, rc_zh.Y, rc_zh.Width, rc_zh.Height, 8.0f,
                        Gdiplus::Color(ctrl_alpha, 29, 37, 84),
                        Gdiplus::Color(ctrl_alpha, 45, 38, 108),
                        Gdiplus::Color(ctrl_alpha, 9, 213, 238));
    } else {
      FillRoundRect(g, rc_zh.X, rc_zh.Y, rc_zh.Width, rc_zh.Height, 8.0f,
                    (!locked && hover_main_ == HIT_LANG_ZH) ? c_elev_hov
                                                            : Gdiplus::Color(ctrl_alpha, 21, 32, 54),
                    Gdiplus::Color(ctrl_alpha, 43, 61, 94));
    }
    if (selected_lang_ == AsrLang::kEn) {
      FillGradRoundRect(g, rc_en.X, rc_en.Y, rc_en.Width, rc_en.Height, 8.0f,
                        Gdiplus::Color(ctrl_alpha, 29, 37, 84),
                        Gdiplus::Color(ctrl_alpha, 45, 38, 108),
                        Gdiplus::Color(ctrl_alpha, 9, 213, 238));
    } else {
      FillRoundRect(g, rc_en.X, rc_en.Y, rc_en.Width, rc_en.Height, 8.0f,
                    (!locked && hover_main_ == HIT_LANG_EN) ? c_elev_hov
                                                            : Gdiplus::Color(ctrl_alpha, 21, 32, 54),
                    Gdiplus::Color(ctrl_alpha, 43, 61, 94));
    }
    std::wstring zh_lbl = Utf8ToWide("\xE2\x97\x8F  Chinese (ZH-28M)");
    std::wstring en_lbl = Utf8ToWide("\xE2\x97\x8F  English (EN-24M)");
    g.DrawString(zh_lbl.c_str(), -1, &f_btn, rc_zh, &sf_center, locked ? &br_dim : &br_text);
    g.DrawString(en_lbl.c_str(), -1, &f_btn, rc_en, &sf_center, locked ? &br_dim : &br_text);
    if (!locked) {
      main_hits_.push_back({HIT_LANG_ZH, rc_zh});
      main_hits_.push_back({HIT_LANG_EN, rc_en});
    }

    // Mode + CPU Threads Row
    float cpu_caption_w = locked ? 82.0f : 38.0f;
    float mode_area_w = w - 40.0f - 28.0f - (cpu_caption_w + 128.0f);
    float mode_btn_w = (mode_area_w - 10.0f) * 0.5f;
    Gdiplus::RectF rc_mstream(34.0f, cy + 51.0f, mode_btn_w, 32.0f);
    Gdiplus::RectF rc_moff(34.0f + mode_btn_w + 10.0f, cy + 51.0f, mode_btn_w, 32.0f);

    Gdiplus::SolidBrush br_cyan_mode(Gdiplus::Color(ctrl_alpha, 9, 213, 238));
    if (is_stream) {
      FillRoundRect(g, rc_mstream.X, rc_mstream.Y, rc_mstream.Width, rc_mstream.Height, 8.0f,
                    Gdiplus::Color(ctrl_alpha, 14, 46, 71), Gdiplus::Color(ctrl_alpha, 9, 213, 238));
      g.DrawString(L"Streaming (60 ms)", -1, &f_btn, rc_mstream, &sf_center, &br_cyan_mode);
    } else {
      FillRoundRect(g, rc_mstream.X, rc_mstream.Y, rc_mstream.Width, rc_mstream.Height, 8.0f,
                    Gdiplus::Color(ctrl_alpha, 21, 32, 54), Gdiplus::Color(ctrl_alpha, 43, 61, 94));
      g.DrawString(L"Streaming (60 ms)", -1, &f_btn, rc_mstream, &sf_center, locked ? &br_dim : &br_sub);
    }

    if (!is_stream) {
      FillRoundRect(g, rc_moff.X, rc_moff.Y, rc_moff.Width, rc_moff.Height, 8.0f,
                    Gdiplus::Color(ctrl_alpha, 14, 46, 71), Gdiplus::Color(ctrl_alpha, 9, 213, 238));
      g.DrawString(L"Offline File", -1, &f_btn, rc_moff, &sf_center, &br_cyan_mode);
    } else {
      FillRoundRect(g, rc_moff.X, rc_moff.Y, rc_moff.Width, rc_moff.Height, 8.0f,
                    Gdiplus::Color(ctrl_alpha, 21, 32, 54), Gdiplus::Color(ctrl_alpha, 43, 61, 94));
      g.DrawString(L"Offline File", -1, &f_btn, rc_moff, &sf_center, locked ? &br_dim : &br_sub);
    }
    if (!locked) {
      main_hits_.push_back({HIT_MODE_STREAM, rc_mstream});
      main_hits_.push_back({HIT_MODE_OFFLINE, rc_moff});
    }

    float tx_base = rc_moff.X + rc_moff.Width + 12.0f;
    Gdiplus::RectF rc_cpu_lbl(tx_base, cy + 51.0f, cpu_caption_w, 32.0f);
    if (locked) {
      g.DrawString(L"LOCK \xB7 CPU:", -1, &f_cap, rc_cpu_lbl, &sf_left, &br_amber);
    } else {
      g.DrawString(L"CPU:", -1, &f_sub, rc_cpu_lbl, &sf_left, &br_sub);
    }

    const int tvals[3] = {1, 2, 4};
    const int thits[3] = {HIT_THREAD_1, HIT_THREAD_2, HIT_THREAD_4};
    for (int i = 0; i < 3; ++i) {
      Gdiplus::RectF trc(tx_base + cpu_caption_w + 2.0f + i * 38.0f, cy + 52.0f, 34.0f, 30.0f);
      bool sel = (num_threads_ == tvals[i]);
      FillRoundRect(g, trc.X, trc.Y, trc.Width, trc.Height, 7.0f,
                    sel ? Gdiplus::Color(ctrl_alpha, 29, 78, 216)
                        : Gdiplus::Color(ctrl_alpha, 21, 32, 54),
                    sel ? Gdiplus::Color(ctrl_alpha, 59, 130, 246)
                        : Gdiplus::Color(ctrl_alpha, 43, 61, 94));
      wchar_t tbuf[8];
      swprintf(tbuf, 8, L"%dT", tvals[i]);
      g.DrawString(tbuf, -1, &f_mono_b, trc, &sf_center, locked ? &br_dim : &br_text);
      if (!locked) {
        main_hits_.push_back({thits[i], trc});
      }
    }

    // 3. Action Bar Card
    float ay = 170.0f;
    FillRoundRect(g, 20.0f, ay, w - 40.0f, 58.0f, 11.0f, c_card, c_border);

    if (is_stream) {
      float act_w = (w - 40.0f - 28.0f - 24.0f) / 3.0f;
      Gdiplus::RectF rc_mic(34.0f, ay + 10.0f, act_w, 38.0f);
      Gdiplus::RectF rc_smp(34.0f + act_w + 12.0f, ay + 10.0f, act_w, 38.0f);
      Gdiplus::RectF rc_wav(34.0f + (act_w + 12.0f) * 2.0f, ay + 10.0f, act_w, 38.0f);

      if (is_mic) {
        FillRoundRect(g, rc_mic.X, rc_mic.Y, rc_mic.Width, rc_mic.Height, 8.0f,
                      Gdiplus::Color(255, 220, 38, 38), Gdiplus::Color(255, 248, 113, 113));
        g.DrawString(L"Stop Mic", -1, &f_btn, rc_mic, &sf_center, &br_text);
        main_hits_.push_back({HIT_LIVE_MIC, rc_mic});
      } else if (busy_.load()) {
        FillRoundRect(g, rc_mic.X, rc_mic.Y, rc_mic.Width, rc_mic.Height, 8.0f,
                      Gdiplus::Color(120, 26, 43, 69), Gdiplus::Color(120, 42, 66, 102));
        g.DrawString(L"Start Live Mic", -1, &f_btn, rc_mic, &sf_center, &br_dim);
      } else {
        FillGradRoundRect(g, rc_mic.X, rc_mic.Y, rc_mic.Width, rc_mic.Height, 8.0f,
                          Gdiplus::Color(255, 56, 189, 248), Gdiplus::Color(255, 59, 130, 246),
                          Gdiplus::Color(255, 96, 165, 250));
        g.DrawString(L"Start Live Mic", -1, &f_btn, rc_mic, &sf_center, &br_dark);
        main_hits_.push_back({HIT_LIVE_MIC, rc_mic});
      }

      FillRoundRect(g, rc_smp.X, rc_smp.Y, rc_smp.Width, rc_smp.Height, 8.0f,
                    (!locked && hover_main_ == HIT_SAMPLE) ? c_elev_hov
                                                           : Gdiplus::Color(ctrl_alpha, 21, 34, 56),
                    Gdiplus::Color(ctrl_alpha, 9, 213, 238));
      g.DrawString(L"Sample (4.0s)", -1, &f_btn, rc_smp, &sf_center, locked ? &br_dim : &br_text);

      FillRoundRect(g, rc_wav.X, rc_wav.Y, rc_wav.Width, rc_wav.Height, 8.0f,
                    (!locked && hover_main_ == HIT_SELECT_WAV)
                        ? c_elev_hov
                        : Gdiplus::Color(ctrl_alpha, 21, 34, 56),
                    Gdiplus::Color(ctrl_alpha, 43, 61, 94));
      g.DrawString(L"Stream WAV...", -1, &f_btn, rc_wav, &sf_center, locked ? &br_dim : &br_sub);

      if (!locked) {
        main_hits_.push_back({HIT_SAMPLE, rc_smp});
        main_hits_.push_back({HIT_SELECT_WAV, rc_wav});
      }
    } else {
      float act_w = (w - 40.0f - 28.0f - 12.0f) * 0.5f;
      Gdiplus::RectF rc_smp(34.0f, ay + 10.0f, act_w, 38.0f);
      Gdiplus::RectF rc_wav(34.0f + act_w + 12.0f, ay + 10.0f, act_w, 38.0f);

      if (locked) {
        FillRoundRect(g, rc_smp.X, rc_smp.Y, rc_smp.Width, rc_smp.Height, 8.0f,
                      Gdiplus::Color(120, 26, 43, 69), Gdiplus::Color(120, 42, 66, 102));
        g.DrawString(L"Transcribe Sample (4.0s)", -1, &f_btn, rc_smp, &sf_center, &br_dim);
      } else {
        FillGradRoundRect(g, rc_smp.X, rc_smp.Y, rc_smp.Width, rc_smp.Height, 8.0f,
                          Gdiplus::Color(255, 56, 189, 248), Gdiplus::Color(255, 59, 130, 246),
                          Gdiplus::Color(255, 96, 165, 250));
        g.DrawString(L"Transcribe Sample (4.0s)", -1, &f_btn, rc_smp, &sf_center, &br_dark);
        main_hits_.push_back({HIT_SAMPLE, rc_smp});
      }

      FillRoundRect(g, rc_wav.X, rc_wav.Y, rc_wav.Width, rc_wav.Height, 8.0f,
                    (!locked && hover_main_ == HIT_SELECT_WAV)
                        ? c_elev_hov
                        : Gdiplus::Color(ctrl_alpha, 21, 34, 56),
                    Gdiplus::Color(ctrl_alpha, 43, 61, 94));
      g.DrawString(L"Select WAV File...", -1, &f_btn, rc_wav, &sf_center, locked ? &br_dim : &br_text);
      if (!locked) {
        main_hits_.push_back({HIT_SELECT_WAV, rc_wav});
      }
    }

    // 4. 4-Metric Isolated ASR vs System Load Telemetry HUD (Matches macOS dc2bb75)
    float my = 240.0f;
    float mh = 114.0f;
    float mw = (w - 40.0f - 30.0f) / 4.0f;

    auto draw_metric_card = [&](int idx,
                                const wchar_t *title,
                                const std::wstring &badge,
                                Gdiplus::Color accent,
                                const std::wstring &val,
                                const std::wstring &primary_detail,
                                const std::wstring &sys_detail) {
      float mx = 20.0f + idx * (mw + 10.0f);
      FillRoundRect(g, mx, my, mw, mh, 11.0f, c_card, c_border);

      // Dot on top-right
      Gdiplus::SolidBrush br_acc(accent);
      float dot_x = mx + mw - 17.0f;
      g.FillEllipse(&br_acc, dot_x, my + 12.5f, 6.5f, 6.5f);

      float title_max_r = dot_x - 5.0f;
      if (!badge.empty()) {
        Gdiplus::RectF bmeas;
        g.MeasureString(badge.c_str(), -1, &f_badge, Gdiplus::PointF(0.0f, 0.0f), &bmeas);
        float bw = std::max(34.0f, bmeas.Width + 10.0f);
        float bx = dot_x - 6.0f - bw;
        Gdiplus::RectF brc(bx, my + 7.5f, bw, 16.5f);
        FillRoundRect(g, brc.X, brc.Y, brc.Width, brc.Height, 8.0f,
                      Gdiplus::Color(42, accent.GetR(), accent.GetG(), accent.GetB()),
                      Gdiplus::Color(90, accent.GetR(), accent.GetG(), accent.GetB()));
        g.DrawString(badge.c_str(), -1, &f_badge, brc, &sf_center, &br_acc);
        title_max_r = bx - 4.0f;
      }

      Gdiplus::RectF rc_t(mx + 11.0f, my + 7.0f, std::max(40.0f, title_max_r - (mx + 11.0f)), 18.0f);
      DrawFitStringLeft(g, title, ui_font_.get(), 10.5f, 8.5f, Gdiplus::FontStyleBold, rc_t, &br_sub);

      Gdiplus::RectF rc_v(mx + 10.0f, my + 27.0f, mw - 20.0f, 28.0f);
      DrawFitStringLeft(g, val, mono_font_.get(), 20.5f, 15.0f, Gdiplus::FontStyleBold, rc_v, &br_text);

      Gdiplus::SolidBrush br_prim(Gdiplus::Color(242, accent.GetR(), accent.GetG(), accent.GetB()));
      Gdiplus::RectF rc_p(mx + 11.0f, my + 57.0f, mw - 21.0f, 18.0f);
      DrawFitStringLeft(g, primary_detail, mono_font_.get(), 10.2f, 8.2f,
                        Gdiplus::FontStyleBold, rc_p, &br_prim);

      Gdiplus::Pen div_pen(Gdiplus::Color(165, 43, 61, 94), 1.0f);
      g.DrawLine(&div_pen, mx + 11.0f, my + 81.0f, mx + mw - 11.0f, my + 81.0f);

      Gdiplus::SolidBrush br_sys(Gdiplus::Color(224, 162, 178, 204));
      Gdiplus::RectF rc_s(mx + 11.0f, my + 87.0f, mw - 21.0f, 18.0f);
      DrawFitStringLeft(g, sys_detail, mono_font_.get(), 9.8f, 8.0f,
                        Gdiplus::FontStyleRegular, rc_s, &br_sys);
    };

    char cbuf[128];

    // Card 0: RTF
    std::wstring rtf_badge;
    if (telemetry_.rtf > 0.0001) {
      snprintf(cbuf, sizeof(cbuf), "%.1fx RT", 1.0 / telemetry_.rtf);
      rtf_badge = Utf8ToWide(cbuf);
    }
    snprintf(cbuf, sizeof(cbuf), "%.4f", telemetry_.rtf);
    std::wstring rtf_val = Utf8ToWide(cbuf);
    if (telemetry_.decode_ms > 0.0) {
      snprintf(cbuf, sizeof(cbuf), "Compute %.1f ms / %.1f s",
               telemetry_.decode_ms, telemetry_.audio_sec);
    } else {
      snprintf(cbuf, sizeof(cbuf), "ASR Compute / Audio");
    }
    std::wstring rtf_prim = Utf8ToWide(cbuf);
    snprintf(cbuf, sizeof(cbuf), "Cold Load: %.1f ms", telemetry_.cold_load_ms);
    std::wstring rtf_sys = Utf8ToWide(cbuf);
    draw_metric_card(0, L"RTF", rtf_badge, c_cyan, rtf_val, rtf_prim, rtf_sys);

    // Card 1: Latency (TTFT vs Decode Latency)
    const wchar_t *lat_title = is_stream ? L"FIRST TOKEN (TTFT)" : L"DECODE LATENCY";
    std::wstring lat_badge = is_stream ? L"60ms" : L"VAD";
    double lat_v = is_stream ? telemetry_.first_token_ms : telemetry_.decode_ms;
    snprintf(cbuf, sizeof(cbuf), "%.1f ms", lat_v);
    std::wstring lat_val = Utf8ToWide(cbuf);
    if (is_stream) {
      snprintf(cbuf, sizeof(cbuf), "Total Compute: %.1f ms", telemetry_.decode_ms);
    } else {
      snprintf(cbuf, sizeof(cbuf), "VAD + Segment Decode");
    }
    std::wstring lat_prim = Utf8ToWide(cbuf);
    snprintf(cbuf, sizeof(cbuf), "Silero VAD: %d seg", telemetry_.vad_segments);
    std::wstring lat_sys = Utf8ToWide(cbuf);
    draw_metric_card(1, lat_title, lat_badge, c_blue, lat_val, lat_prim, lat_sys);

    // Card 2: ASR Memory vs System RAM
    std::wstring mem_badge = is_mic
        ? L"LIVE"
        : (telemetry_.has_run ? (telemetry_.last_run_was_file ? L"FILE AVG" : L"MIC") : L"IDLE");
    double mem_head = (telemetry_.has_run && telemetry_.last_run_was_file && !is_mic)
        ? telemetry_.asr_mem_avg_mb
        : telemetry_.asr_mem_current_mb;
    snprintf(cbuf, sizeof(cbuf), "%.1f MB", mem_head);
    std::wstring mem_val = Utf8ToWide(cbuf);
    if (telemetry_.has_run) {
      snprintf(cbuf, sizeof(cbuf), "ASR Avg %.1f \xC2\xB7 Peak %.1f MB",
               telemetry_.asr_mem_avg_mb, telemetry_.asr_mem_peak_mb);
    } else if (telemetry_.asr_mem_current_mb > 0.1) {
      snprintf(cbuf, sizeof(cbuf), "ASR Model Resident (Idle)");
    } else if (active_st.installed) {
      snprintf(cbuf, sizeof(cbuf), "ASR Standby (Ready)");
    } else {
      snprintf(cbuf, sizeof(cbuf), "No ASR Model Installed");
    }
    std::wstring mem_prim = Utf8ToWide(cbuf);
    double sys_mem_pct = (telemetry_.sys_mem_total_gb > 0.0)
        ? (telemetry_.sys_mem_used_gb * 100.0 / telemetry_.sys_mem_total_gb)
        : 0.0;
    snprintf(cbuf, sizeof(cbuf), "Sys %.1f/%.0f GB (%.0f%%) \xC2\xB7 UI %.0fM",
             telemetry_.sys_mem_used_gb, telemetry_.sys_mem_total_gb,
             sys_mem_pct, telemetry_.ui_shell_mb);
    std::wstring mem_sys = Utf8ToWide(cbuf);
    draw_metric_card(2, L"ASR MEMORY", mem_badge, c_green, mem_val, mem_prim, mem_sys);

    // Card 3: ASR CPU Load vs System Other CPU
    if (is_mic) {
      snprintf(cbuf, sizeof(cbuf), "LIVE %dT", num_threads_);
    } else if (telemetry_.has_run && telemetry_.last_run_was_file) {
      snprintf(cbuf, sizeof(cbuf), "AVG %dT", num_threads_);
    } else {
      snprintf(cbuf, sizeof(cbuf), "%dT", num_threads_);
    }
    std::wstring cpu_badge = Utf8ToWide(cbuf);
    double cpu_head = is_mic
        ? telemetry_.asr_cpu_current_pct
        : ((telemetry_.has_run && telemetry_.last_run_was_file)
               ? telemetry_.asr_cpu_avg_pct
               : telemetry_.asr_cpu_current_pct);
    snprintf(cbuf, sizeof(cbuf), "%.1f %%", cpu_head);
    std::wstring cpu_val = Utf8ToWide(cbuf);
    if (telemetry_.has_run) {
      snprintf(cbuf, sizeof(cbuf), "ASR Avg %.1f%% \xC2\xB7 Peak %.1f%%",
               telemetry_.asr_cpu_avg_pct, telemetry_.asr_cpu_peak_pct);
    } else {
      snprintf(cbuf, sizeof(cbuf), "ASR Idle (%d-Thread Engine)", num_threads_);
    }
    std::wstring cpu_prim = Utf8ToWide(cbuf);
    snprintf(cbuf, sizeof(cbuf), "Sys Other %.1f%% \xC2\xB7 %d-Core",
             telemetry_.sys_cpu_other_pct, std::max(1, telemetry_.sys_logical_cores));
    std::wstring cpu_sys = Utf8ToWide(cbuf);
    draw_metric_card(3, L"ASR CPU LOAD", cpu_badge, c_violet, cpu_val, cpu_prim, cpu_sys);

    // 5. Transcript Output Card
    float ty = 366.0f;
    float th = h - ty - 40.0f;
    FillRoundRect(g, 20.0f, ty, w - 40.0f, th, 11.0f, c_card, c_border);

    g.DrawString(L"TRANSCRIPT OUTPUT", -1, &f_cap, Gdiplus::PointF(34.0f, ty + 14.0f), &br_sub);
    Gdiplus::RectF tx_hdr_meas;
    g.MeasureString(L"TRANSCRIPT OUTPUT", -1, &f_cap, Gdiplus::PointF(0.0f, 0.0f), &tx_hdr_meas);

    std::wstring src_w = Utf8ToWide(tx_source_tag_);
    Gdiplus::RectF src_meas;
    g.MeasureString(src_w.c_str(), -1, &f_mono_sm, Gdiplus::PointF(0.0f, 0.0f), &src_meas);
    float pill_w = std::min(360.0f, std::max(72.0f, src_meas.Width + 18.0f));
    float src_x = 34.0f + tx_hdr_meas.Width + 10.0f;
    Gdiplus::RectF rc_src(src_x, ty + 10.0f, pill_w, 22.0f);
    FillRoundRect(g, rc_src.X, rc_src.Y, rc_src.Width, rc_src.Height, 10.0f,
                  Gdiplus::Color(255, 14, 41, 61), Gdiplus::Color(255, 22, 78, 99));
    g.DrawString(src_w.c_str(), -1, &f_mono_sm, rc_src, &sf_center, &br_cyan);

    Gdiplus::RectF rc_clear(w - 92.0f, ty + 9.0f, 58.0f, 25.0f);
    Gdiplus::RectF rc_copy(rc_clear.X - 66.0f, ty + 9.0f, 58.0f, 25.0f);
    FillRoundRect(g, rc_copy.X, rc_copy.Y, rc_copy.Width, rc_copy.Height, 6.0f,
                  hover_main_ == HIT_COPY ? c_elev_hov : c_elev, c_border);
    FillRoundRect(g, rc_clear.X, rc_clear.Y, rc_clear.Width, rc_clear.Height, 6.0f,
                  hover_main_ == HIT_CLEAR ? c_elev_hov : c_elev, c_border);
    g.DrawString(L"Copy", -1, &f_sub, rc_copy, &sf_center, &br_text);
    g.DrawString(L"Clear", -1, &f_sub, rc_clear, &sf_center, &br_text);
    main_hits_.push_back({HIT_COPY, rc_copy});
    main_hits_.push_back({HIT_CLEAR, rc_clear});

    Gdiplus::RectF rc_tx_body(34.0f, ty + 44.0f, w - 68.0f, th - 56.0f);
    if (!current_transcript_.empty()) {
      std::wstring tx_w = Utf8ToWide(current_transcript_);
      g.DrawString(tx_w.c_str(), -1, &f_tx, rc_tx_body, nullptr, &br_text);
    } else {
      std::wstring ph = active_st.installed
          ? L"Click 'Sample (4.0s)', 'Start Live Mic', or 'Stream WAV...' to run 100% local ASR."
          : L"Zero ASR weights are bundled in VoxNexusOpenASR.exe. Click 'Manage Models' above to "
            L"import VoxNexus-ASR-zh-mnn.zip or VoxNexus-ASR-en-mnn.zip.";
      g.DrawString(ph.c_str(), -1, &f_sub, rc_tx_body, nullptr, &br_sub);
    }

    // 6. Footer Bar
    float fy = h - 29.0f;
    Gdiplus::SolidBrush br_fdot(active_st.installed ? c_green : c_amber);
    g.FillEllipse(&br_fdot, 22.0f, fy + 6.0f, 8.0f, 8.0f);
    std::wstring foot_w = Utf8ToWide(footer_status_);
    Gdiplus::RectF rc_fl(36.0f, fy, w - 260.0f, 20.0f);
    g.DrawString(foot_w.c_str(), -1, &f_sub, rc_fl, &sf_left, &br_sub);

    std::wstring fr_w = Utf8ToWide("100% Local \xC2\xB7 Zero Cloud Upload");
    Gdiplus::RectF rc_fr(w - 230.0f, fy, 210.0f, 20.0f);
    g.DrawString(fr_w.c_str(), -1, &f_sub, rc_fr, &sf_right, &br_sub);

    return bmp;
  }

  std::unique_ptr<Gdiplus::Bitmap> RenderManageModelsBitmap(int w, int h) {
    auto bmp = std::make_unique<Gdiplus::Bitmap>(w, h, PixelFormat32bppARGB);
    Gdiplus::Graphics g(bmp.get());
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    const Gdiplus::Color c_bg(255, 11, 18, 32);
    const Gdiplus::Color c_card(255, 19, 29, 48);
    const Gdiplus::Color c_elev(255, 25, 38, 62);
    const Gdiplus::Color c_elev_hov(255, 34, 52, 84);
    const Gdiplus::Color c_border(255, 43, 61, 94);
    const Gdiplus::Color c_text(255, 244, 247, 252);
    const Gdiplus::Color c_sub(255, 162, 178, 204);
    const Gdiplus::Color c_cyan(255, 9, 213, 238);
    const Gdiplus::Color c_blue(255, 37, 99, 235);
    const Gdiplus::Color c_green(255, 16, 185, 129);
    const Gdiplus::Color c_amber(255, 245, 158, 11);
    const Gdiplus::Color c_red_soft(255, 44, 21, 30);
    const Gdiplus::Color c_red_bdr(255, 127, 29, 29);

    g.Clear(c_bg);
    modal_hits_.clear();

    Gdiplus::Font f_title(ui_font_.get(), 17.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font f_h(ui_font_.get(), 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font f_sub(ui_font_.get(), 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font f_btn(ui_font_.get(), 11.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font f_mono(mono_font_.get(), 11.2f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush br_text(c_text);
    Gdiplus::SolidBrush br_sub(c_sub);
    Gdiplus::SolidBrush br_cyan(c_cyan);
    Gdiplus::SolidBrush br_red(Gdiplus::Color(255, 248, 113, 113));
    Gdiplus::SolidBrush br_dark(Gdiplus::Color(255, 8, 16, 30));

    Gdiplus::StringFormat sf_center;
    sf_center.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf_center.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf_center.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    Gdiplus::StringFormat sf_left;
    sf_left.SetAlignment(Gdiplus::StringAlignmentNear);
    sf_left.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf_left.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sf_left.SetTrimming(Gdiplus::StringTrimmingEllipsisPath);

    // Header
    std::wstring hdr_w = Utf8ToWide("Model Manager \xC2\xB7 Gated MNN Weights");
    g.DrawString(hdr_w.c_str(), -1, &f_title, Gdiplus::PointF(20.0f, 14.0f), &br_text);
    std::wstring sub_w =
        Utf8ToWide("Zero bundled ASR weights \xC2\xB7 4 local & Hugging Face WinHTTP import channels");
    g.DrawString(sub_w.c_str(), -1, &f_sub, Gdiplus::PointF(20.0f, 38.0f), &br_sub);

    Gdiplus::RectF rc_done(w - 86.0f, 16.0f, 66.0f, 30.0f);
    FillRoundRect(g, rc_done.X, rc_done.Y, rc_done.Width, rc_done.Height, 15.0f,
                  hover_modal_ == MHIT_DONE ? c_elev_hov : c_elev, c_cyan);
    g.DrawString(L"Done", -1, &f_btn, rc_done, &sf_center, &br_cyan);
    modal_hits_.push_back({MHIT_DONE, rc_done});

    // Status pills
    ModelStatus zh_st = QueryModelStatus(AsrLang::kZh);
    ModelStatus en_st = QueryModelStatus(AsrLang::kEn);
    auto draw_st = [&](float x, float pw, const char *lbl, const ModelStatus &s) {
      Gdiplus::RectF rc(x, 62.0f, pw, 30.0f);
      FillRoundRect(g, rc.X, rc.Y, rc.Width, rc.Height, 8.0f,
                    s.installed ? Gdiplus::Color(255, 13, 46, 42) : Gdiplus::Color(255, 46, 34, 16),
                    s.installed ? c_green : c_amber);
      std::ostringstream oss;
      oss << "\xE2\x97\x8F  " << lbl << " \xC2\xB7 ";
      if (s.installed) {
        oss << "Ready (" << std::fixed << std::setprecision(1)
            << (static_cast<double>(s.total_bytes) / (1024.0 * 1024.0)) << " MB)";
      } else {
        oss << "Not Installed";
      }
      Gdiplus::SolidBrush br(s.installed ? Gdiplus::Color(255, 52, 211, 153)
                                         : Gdiplus::Color(255, 251, 191, 36));
      std::wstring ws = Utf8ToWide(oss.str());
      g.DrawString(ws.c_str(), -1, &f_btn, rc, &sf_center, &br);
    };
    float pw = (w - 50.0f) * 0.5f;
    draw_st(20.0f, pw, "Chinese (ZH-28M)", zh_st);
    draw_st(30.0f + pw, pw, "English (EN-24M)", en_st);

    // Gate & Commercial License Card
    float y = 102.0f;
    FillRoundRect(g, 20.0f, y, w - 40.0f, 118.0f, 10.0f, c_card, c_border);
    g.DrawString(L"Gated Model Access & Commercial Registration", -1, &f_h,
                 Gdiplus::PointF(32.0f, y + 10.0f), &br_cyan);
    Gdiplus::RectF rc_gd(32.0f, y + 31.0f, w - 64.0f, 46.0f);
    g.DrawString(
        L"Official 8-bit MNN weights (voxnexusai/VoxNexus-ASR-zh-28M-v1 & en-24M-v1) are free for "
        L"evaluation and research. Unlock gated access on Hugging Face once, and register before "
        L"commercial deployment at voxnexus.ai/community-license/register.",
        -1, &f_sub, rc_gd, nullptr, &br_sub);

    Gdiplus::RectF rc_hf(32.0f, y + 81.0f, 198.0f, 27.0f);
    Gdiplus::RectF rc_cm(240.0f, y + 81.0f, 198.0f, 27.0f);
    FillRoundRect(g, rc_hf.X, rc_hf.Y, rc_hf.Width, rc_hf.Height, 7.0f,
                  hover_modal_ == MHIT_OPEN_HF ? c_elev_hov : c_elev, c_border);
    FillRoundRect(g, rc_cm.X, rc_cm.Y, rc_cm.Width, rc_cm.Height, 7.0f,
                  hover_modal_ == MHIT_OPEN_COMM ? c_elev_hov : c_elev, c_border);
    g.DrawString(L"Open Hugging Face Models", -1, &f_btn, rc_hf, &sf_center, &br_text);
    g.DrawString(L"Commercial License Portal", -1, &f_btn, rc_cm, &sf_center, &br_cyan);
    modal_hits_.push_back({MHIT_OPEN_HF, rc_hf});
    modal_hits_.push_back({MHIT_OPEN_COMM, rc_cm});

    auto draw_num = [&](float nx, float ny, const wchar_t *n) {
      Gdiplus::SolidBrush bc(c_cyan);
      g.FillEllipse(&bc, nx, ny, 20.0f, 20.0f);
      Gdiplus::RectF r(nx, ny, 20.0f, 20.0f);
      g.DrawString(n, -1, &f_btn, r, &sf_center, &br_dark);
    };

    // Channel 1: .zip Archive
    y = 230.0f;
    FillRoundRect(g, 20.0f, y, w - 40.0f, 104.0f, 10.0f, c_card, c_border);
    draw_num(32.0f, y + 10.0f, L"1");
    std::wstring ch1_t =
        Utf8ToWide("Import Single-File .zip Bundle (Recommended \xC2\xB7 No Token Needed)");
    g.DrawString(ch1_t.c_str(), -1, &f_h, Gdiplus::PointF(58.0f, y + 11.0f), &br_text);
    g.DrawString(
        L"Pick VoxNexus-ASR-zh-mnn.zip (29.51 MiB) or VoxNexus-ASR-en-mnn.zip (24.50 MiB); "
        L"verified via built-in RFC 1951 inflate (CRC-32 + companion LICENSE & NOTICE).",
        -1, &f_sub, Gdiplus::RectF(32.0f, y + 33.0f, w - 64.0f, 32.0f), nullptr, &br_sub);

    Gdiplus::RectF rc_zzh(32.0f, y + 67.0f, 178.0f, 28.0f);
    Gdiplus::RectF rc_zen(220.0f, y + 67.0f, 178.0f, 28.0f);
    FillRoundRect(g, rc_zzh.X, rc_zzh.Y, rc_zzh.Width, rc_zzh.Height, 7.0f, c_cyan, c_cyan);
    FillRoundRect(g, rc_zen.X, rc_zen.Y, rc_zen.Width, rc_zen.Height, 7.0f,
                  hover_modal_ == MHIT_ZIP_EN ? c_elev_hov : c_elev, c_border);
    g.DrawString(L"Import ZH-28M .zip...", -1, &f_btn, rc_zzh, &sf_center, &br_dark);
    g.DrawString(L"Import EN-24M .zip...", -1, &f_btn, rc_zen, &sf_center, &br_text);
    modal_hits_.push_back({MHIT_ZIP_ZH, rc_zzh});
    modal_hits_.push_back({MHIT_ZIP_EN, rc_zen});

    // Channel 2: WinHTTP HF_TOKEN Download
    y = 344.0f;
    FillRoundRect(g, 20.0f, y, w - 40.0f, 98.0f, 10.0f, c_card, c_border);
    draw_num(32.0f, y + 10.0f, L"2");
    g.DrawString(L"Download Directly via WinHTTP with Hugging Face Token (HF_TOKEN)",
                 -1, &f_h, Gdiplus::PointF(58.0f, y + 11.0f), &br_text);
    g.DrawString(
        L"Streams gated model .zip over TLS from huggingface.co/voxnexusai into %LOCALAPPDATA%.",
        -1, &f_sub, Gdiplus::PointF(32.0f, y + 34.0f), &br_sub);

    Gdiplus::RectF rc_tok(32.0f, y + 57.0f, w - 458.0f, 30.0f);
    FillRoundRect(g, rc_tok.X, rc_tok.Y, rc_tok.Width, rc_tok.Height, 7.0f,
                  c_bg, token_focused_ ? c_cyan : c_border);
    std::wstring tok_disp;
    if (hf_token_input_.empty()) {
      tok_disp = L"Click or press Paste: hf_...";
      Gdiplus::RectF tr(rc_tok.X + 10.0f, rc_tok.Y, rc_tok.Width - 16.0f, rc_tok.Height);
      g.DrawString(tok_disp.c_str(), -1, &f_mono, tr, &sf_left, &br_sub);
    } else {
      std::string masked = hf_token_input_.substr(0, std::min<size_t>(6, hf_token_input_.size())) +
                           std::string(std::max<size_t>(4, hf_token_input_.size() > 6
                                                               ? hf_token_input_.size() - 6
                                                               : 4),
                                       '*');
      tok_disp = Utf8ToWide(masked);
      Gdiplus::RectF tr(rc_tok.X + 10.0f, rc_tok.Y, rc_tok.Width - 16.0f, rc_tok.Height);
      g.DrawString(tok_disp.c_str(), -1, &f_mono, tr, &sf_left, &br_text);
    }
    modal_hits_.push_back({MHIT_TOKEN_BOX, rc_tok});

    Gdiplus::RectF rc_paste(rc_tok.X + rc_tok.Width + 8.0f, y + 57.0f, 64.0f, 30.0f);
    Gdiplus::RectF rc_dl_zh(rc_paste.X + 72.0f, y + 57.0f, 152.0f, 30.0f);
    Gdiplus::RectF rc_dl_en(rc_dl_zh.X + 160.0f, y + 57.0f, 152.0f, 30.0f);
    FillRoundRect(g, rc_paste.X, rc_paste.Y, rc_paste.Width, rc_paste.Height, 7.0f,
                  hover_modal_ == MHIT_PASTE_TOK ? c_elev_hov : c_elev, c_border);
    FillRoundRect(g, rc_dl_zh.X, rc_dl_zh.Y, rc_dl_zh.Width, rc_dl_zh.Height, 7.0f, c_blue, c_blue);
    FillRoundRect(g, rc_dl_en.X, rc_dl_en.Y, rc_dl_en.Width, rc_dl_en.Height, 7.0f, c_blue, c_blue);
    g.DrawString(L"Paste", -1, &f_btn, rc_paste, &sf_center, &br_text);
    g.DrawString(L"Download ZH-28M", -1, &f_btn, rc_dl_zh, &sf_center, &br_text);
    g.DrawString(L"Download EN-24M", -1, &f_btn, rc_dl_en, &sf_center, &br_text);
    modal_hits_.push_back({MHIT_PASTE_TOK, rc_paste});
    modal_hits_.push_back({MHIT_DL_ZH, rc_dl_zh});
    modal_hits_.push_back({MHIT_DL_EN, rc_dl_en});

    // Channel 3 & 4: Folder Picker & Local Drop Folder (Open / Rescan / Clear)
    y = 452.0f;
    FillRoundRect(g, 20.0f, y, w - 40.0f, 108.0f, 10.0f, c_card, c_border);
    draw_num(32.0f, y + 10.0f, L"3");
    g.DrawString(L"Local Folder Import & Drop Directory (%LOCALAPPDATA%)",
                 -1, &f_h, Gdiplus::PointF(58.0f, y + 11.0f), &br_text);
    std::wstring ch3_desc =
        Utf8ToWide("Drop files/.zip into " + model_root_ + "\\{zh,en} or pick an unzipped folder:");
    Gdiplus::RectF rc_ch3_d(32.0f, y + 34.0f, w - 64.0f, 20.0f);
    g.DrawString(ch3_desc.c_str(), -1, &f_sub, rc_ch3_d, &sf_left, &br_sub);

    Gdiplus::RectF rc_dzh(32.0f, y + 65.0f, 116.0f, 28.0f);
    Gdiplus::RectF rc_den(156.0f, y + 65.0f, 116.0f, 28.0f);
    Gdiplus::RectF rc_open(280.0f, y + 65.0f, 140.0f, 28.0f);
    Gdiplus::RectF rc_scan(428.0f, y + 65.0f, 114.0f, 28.0f);
    Gdiplus::RectF rc_clr(550.0f, y + 65.0f, 126.0f, 28.0f);

    FillRoundRect(g, rc_dzh.X, rc_dzh.Y, rc_dzh.Width, rc_dzh.Height, 7.0f,
                  hover_modal_ == MHIT_DIR_ZH ? c_elev_hov : c_elev, c_border);
    FillRoundRect(g, rc_den.X, rc_den.Y, rc_den.Width, rc_den.Height, 7.0f,
                  hover_modal_ == MHIT_DIR_EN ? c_elev_hov : c_elev, c_border);
    FillRoundRect(g, rc_open.X, rc_open.Y, rc_open.Width, rc_open.Height, 7.0f,
                  hover_modal_ == MHIT_OPEN_DROP ? c_elev_hov : c_elev, c_border);
    FillRoundRect(g, rc_scan.X, rc_scan.Y, rc_scan.Width, rc_scan.Height, 7.0f,
                  hover_modal_ == MHIT_RESCAN ? c_elev_hov : c_elev, c_cyan);
    FillRoundRect(g, rc_clr.X, rc_clr.Y, rc_clr.Width, rc_clr.Height, 7.0f,
                  c_red_soft, c_red_bdr);

    g.DrawString(L"ZH Folder...", -1, &f_btn, rc_dzh, &sf_center, &br_text);
    g.DrawString(L"EN Folder...", -1, &f_btn, rc_den, &sf_center, &br_text);
    g.DrawString(L"Open Drop Folder", -1, &f_btn, rc_open, &sf_center, &br_text);
    g.DrawString(L"Rescan Folder", -1, &f_btn, rc_scan, &sf_center, &br_cyan);
    g.DrawString(L"Clear Models", -1, &f_btn, rc_clr, &sf_center, &br_red);

    modal_hits_.push_back({MHIT_DIR_ZH, rc_dzh});
    modal_hits_.push_back({MHIT_DIR_EN, rc_den});
    modal_hits_.push_back({MHIT_OPEN_DROP, rc_open});
    modal_hits_.push_back({MHIT_RESCAN, rc_scan});
    modal_hits_.push_back({MHIT_CLEAR_MODELS, rc_clr});

    // Bottom status banner
    FillRoundRect(g, 20.0f, 572.0f, w - 40.0f, 50.0f, 8.0f,
                  Gdiplus::Color(255, 16, 25, 42), c_border);
    std::wstring fb_w = Utf8ToWide(modal_feedback_);
    Gdiplus::RectF rc_fb(32.0f, 578.0f, w - 64.0f, 38.0f);
    g.DrawString(fb_w.c_str(), -1, &f_mono, rc_fb, nullptr, &br_sub);

    return bmp;
  }

  void ShowManageModelsWindow(bool auto_mode) {
    if (!auto_mode && IsConfigLocked()) return;
    if (hwnd_modal_) {
      SetForegroundWindow(hwnd_modal_);
      return;
    }
    RECT rc = {0, 0, 720, 640};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRect(&rc, style, FALSE);
    hwnd_modal_ = CreateWindowExW(
        0, L"VoxNexusOpenASRModalWnd", L"Manage Models - VoxNexus OpenASR", style,
        90, 45, rc.right - rc.left, rc.bottom - rc.top,
        hwnd_main_, nullptr, hinst_, this);
    if (!hwnd_modal_) return;
    if (!auto_mode) EnableWindow(hwnd_main_, FALSE);
    ShowWindow(hwnd_modal_, SW_SHOW);
    UpdateWindow(hwnd_modal_);
  }

  void ShowLicensesMessageBox() {
    std::string notices_path = FindResource("THIRD_PARTY_NOTICES.txt");
    std::string body =
        "100% On-Device Speech Recognition - Zero Cloud Upload\n\n"
        "VoxNexus OpenASR processes all WinMM microphone PCM streams and WAV files strictly "
        "in local memory using VoxNexus-sherpa-mnn (Apache-2.0) and Silero VAD (MIT). "
        "Zero audio waveforms, transcripts, or analytics leave your computer.\n\n";
    if (!notices_path.empty()) {
      std::string extra = ReadTextFileUtf8(notices_path);
      if (extra.size() > 1400) extra = extra.substr(0, 1400) + "\n...";
      body += extra;
    }
    std::wstring wbody = Utf8ToWide(body);
    MessageBoxW(ActiveOwnerHwnd(), wbody.c_str(), L"Privacy Guarantee & Open-Source Notices",
                MB_OK | MB_ICONINFORMATION);
  }

  /* =======================================================================
   * CLI Automation & E2E Report Generator
   * ======================================================================= */

  static void PumpWinMessagesMs(int ms) {
    double deadline = MonotonicMs() + static_cast<double>(ms);
    while (MonotonicMs() < deadline) {
      MSG msg;
      while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      Sleep(10);
    }
  }

  void RunCliAutomation() {
    PumpWinMessagesMs(120);
    CalibrateMemoryMetricAndBaseline();

    std::string msg;
    if (!cli_.import_zip_zh.empty()) {
      if (!ImportZipForLang(AsrLang::kZh, cli_.import_zip_zh, &msg)) {
        fprintf(stderr, "[autorun] ZH ZIP import error: %s\n", msg.c_str());
        exit_code_ = 2;
      } else {
        modal_feedback_ = msg;
      }
    }
    if (!cli_.import_zip_en.empty()) {
      if (!ImportZipForLang(AsrLang::kEn, cli_.import_zip_en, &msg)) {
        fprintf(stderr, "[autorun] EN ZIP import error: %s\n", msg.c_str());
        exit_code_ = 2;
      } else {
        modal_feedback_ = "Installed ZH-28M & EN-24M into " + model_root_;
      }
    }

    RefreshSystemMemorySnapshot();
    InvalidateRect(hwnd_main_, nullptr, FALSE);
    PumpWinMessagesMs(120);

    if (!cli_.screenshot_models.empty()) {
      ShowManageModelsWindow(true);
      PumpWinMessagesMs(160);
      auto mbmp = RenderManageModelsBitmap(720, 640);
      if (!SaveBitmapPngUtf8(mbmp.get(), cli_.screenshot_models)) {
        fprintf(stderr, "[autorun] Failed saving models PNG: %s\n",
                cli_.screenshot_models.c_str());
        exit_code_ = 3;
      }
      if (hwnd_modal_) {
        DestroyWindow(hwnd_modal_);
        hwnd_modal_ = nullptr;
      }
      PumpWinMessagesMs(80);
    }

    struct CaseSpec {
      const char *id;
      AsrLang lang;
      AsrMode mode;
      const char *sample;
    };
    const std::vector<CaseSpec> specs = {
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
        InvalidateRect(hwnd_main_, nullptr, FALSE);
        PumpWinMessagesMs(60);

        std::string txt, err;
        TelemetrySnapshot tel;
        bool ok = !wav.empty() &&
                  ExecuteWavInference(AsrLang::kZh, AsrMode::kStreaming, num_threads_, wav, &txt, &tel, &err);
        bool case_pass = ok && !TrimString(txt).empty() && st.has_license && st.has_notice;
        if (!case_pass) all_passed = false;
        if (ok) {
          ApplyInferenceOutcome(AsrMode::kStreaming, "sample_zh_16k.wav", txt, tel);
          InvalidateRect(hwnd_main_, nullptr, FALSE);
          PumpWinMessagesMs(100);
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
      for (const auto &sp : specs) {
        if (cli_.autorun != "all" && cli_.autorun != sp.id) continue;
        if (selected_lang_ != sp.lang) {
          selected_lang_ = sp.lang;
          ResetRunTelemetryForConfigChange();
        }
        selected_mode_ = sp.mode;

        std::string wav = FindResource(sp.sample);
        std::string txt, err;
        TelemetrySnapshot tel;
        bool ok = !wav.empty() &&
                  ExecuteWavInference(sp.lang, sp.mode, num_threads_, wav, &txt, &tel, &err);

        ModelStatus st = QueryModelStatus(sp.lang);
        bool case_pass = ok && !TrimString(txt).empty() && st.has_license && st.has_notice;
        if (!case_pass) all_passed = false;

        if (ok) {
          ApplyInferenceOutcome(sp.mode, sp.sample, txt, tel);
          InvalidateRect(hwnd_main_, nullptr, FALSE);
          PumpWinMessagesMs(140);

          if (std::string(sp.id) == "zh-stream" && !cli_.screenshot_zh.empty()) {
            auto b = RenderMainBitmap(920, 660);
            SaveBitmapPngUtf8(b.get(), cli_.screenshot_zh);
          }
          if (std::string(sp.id) == "en-stream" && !cli_.screenshot_en.empty()) {
            auto b = RenderMainBitmap(920, 660);
            SaveBitmapPngUtf8(b.get(), cli_.screenshot_en);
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
      auto b = RenderMainBitmap(920, 660);
      if (!SaveBitmapPngUtf8(b.get(), cli_.screenshot_main)) {
        all_passed = false;
      }
    }

    if (!cli_.report_json.empty()) {
      WriteReportJson(cli_.report_json, results, all_passed);
    }

    if (!all_passed && exit_code_ == 0) exit_code_ = 1;
    DestroyWindow(hwnd_main_);
  }

  void WriteReportJson(const std::string &path,
                       const std::vector<CaseResult> &results,
                       bool all_passed) const {
    std::ostringstream out;
    out << std::fixed << std::setprecision(4);
    out << "{\n"
        << "  \"appName\": \"VoxNexus OpenASR\",\n"
        << "  \"version\": \"" << kAppVersion << "\",\n"
        << "  \"platform\": \"windows-x64\",\n"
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
          << "      \"workingSetMb\": " << r.telemetry.mem_ws_mb << ",\n"
          << "      \"memoryMetric\": \"" << (use_private_usage_.load() ? "PrivateUsage" : "WorkingSetSize") << "\",\n"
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
    WriteTextFileUtf8(path, out.str());
  }

  /* =======================================================================
   * Window Procedures
   * ======================================================================= */

  static int HitTestList(const std::vector<HitTarget> &list, int x, int y) {
    Gdiplus::PointF pt(static_cast<float>(x), static_cast<float>(y));
    for (const auto &h : list) {
      if (h.rect.Contains(pt)) return h.id;
    }
    return 0;
  }

  static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    OpenAsrWinApp *self = nullptr;
    if (msg == WM_NCCREATE) {
      auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
      self = static_cast<OpenAsrWinApp *>(cs->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
      self = reinterpret_cast<OpenAsrWinApp *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
      case WM_ERASEBKGND:
        return 1;
      case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = std::max<int>(rc.right - rc.left, 100);
        int h = std::max<int>(rc.bottom - rc.top, 100);
        auto bmp = self->RenderMainBitmap(w, h);
        Gdiplus::Graphics g(hdc);
        g.DrawImage(bmp.get(), 0, 0);
        EndPaint(hwnd, &ps);
        return 0;
      }
      case WM_MOUSEMOVE: {
        int x = static_cast<short>(LOWORD(lp));
        int y = static_cast<short>(HIWORD(lp));
        int hit = HitTestList(self->main_hits_, x, y);
        if (hit != self->hover_main_) {
          self->hover_main_ = hit;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
      }
      case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && self->hover_main_ != HIT_NONE) {
          SetCursor(LoadCursor(nullptr, IDC_HAND));
          return TRUE;
        }
        break;
      case WM_LBUTTONDOWN: {
        int x = static_cast<short>(LOWORD(lp));
        int y = static_cast<short>(HIWORD(lp));
        self->OnMainClick(HitTestList(self->main_hits_, x, y));
        return 0;
      }
      case WM_VN_UI_TASK: {
        auto *fn = reinterpret_cast<std::function<void()> *>(lp);
        if (fn) {
          (*fn)();
          delete fn;
        }
        return 0;
      }
      case WM_TIMER:
        if (wp == TIMER_AUTORUN) {
          KillTimer(hwnd, TIMER_AUTORUN);
          self->RunCliAutomation();
          return 0;
        }
        if (wp == TIMER_INIT_PRELOAD) {
          KillTimer(hwnd, TIMER_INIT_PRELOAD);
          self->CalibrateMemoryMetricAndBaseline();
          self->PreloadActiveModelAsync();
          return 0;
        }
        if (wp == TIMER_SYS_TELEM) {
          self->PollSystemTelemetryTick();
          return 0;
        }
        break;
      case WM_DESTROY:
        self->shutting_down_.store(true);
        KillTimer(hwnd, TIMER_SYS_TELEM);
        KillTimer(hwnd, TIMER_INIT_PRELOAD);
        self->StopLiveMic();
        PostQuitMessage(self->exit_code_);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
  }

  void SelectLanguage(AsrLang lang) {
    if (IsConfigLocked() || selected_lang_ == lang) return;
    selected_lang_ = lang;
    ResetRunTelemetryForConfigChange();
    PreloadActiveModelAsync();
  }

  void SelectMode(AsrMode mode) {
    if (IsConfigLocked() || selected_mode_ == mode) return;
    selected_mode_ = mode;
  }

  void SelectThreads(int t) {
    if (IsConfigLocked() || num_threads_ == t) return;
    num_threads_ = t;
    ResetRunTelemetryForConfigChange();
    PreloadActiveModelAsync();
  }

  void OnMainClick(int hit) {
    if (hit == HIT_NONE) return;
    switch (hit) {
      case HIT_MANAGE_MODELS:
        ShowManageModelsWindow(false);
        break;
      case HIT_LICENSES:
        ShowLicensesMessageBox();
        break;
      case HIT_LANG_ZH:
        SelectLanguage(AsrLang::kZh);
        break;
      case HIT_LANG_EN:
        SelectLanguage(AsrLang::kEn);
        break;
      case HIT_MODE_STREAM:
        SelectMode(AsrMode::kStreaming);
        break;
      case HIT_MODE_OFFLINE:
        SelectMode(AsrMode::kOffline);
        break;
      case HIT_THREAD_1:
        SelectThreads(1);
        break;
      case HIT_THREAD_2:
        SelectThreads(2);
        break;
      case HIT_THREAD_4:
        SelectThreads(4);
        break;
      case HIT_LIVE_MIC:
        ToggleLiveMic();
        break;
      case HIT_SAMPLE:
        RunBundledSampleAsync();
        break;
      case HIT_SELECT_WAV:
        PickAndRunWavFile();
        break;
      case HIT_COPY:
        CopyTranscriptToClipboard();
        break;
      case HIT_CLEAR:
        current_transcript_.clear();
        tx_source_tag_ = "Cleared";
        footer_status_ = "Transcript cleared.";
        break;
    }
    InvalidateRect(hwnd_main_, nullptr, FALSE);
  }

  static LRESULT CALLBACK ModalWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    OpenAsrWinApp *self = nullptr;
    if (msg == WM_NCCREATE) {
      auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
      self = static_cast<OpenAsrWinApp *>(cs->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
      self = reinterpret_cast<OpenAsrWinApp *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
      case WM_ERASEBKGND:
        return 1;
      case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        auto bmp = self->RenderManageModelsBitmap(
            std::max<int>(rc.right - rc.left, 100),
            std::max<int>(rc.bottom - rc.top, 100));
        Gdiplus::Graphics g(hdc);
        g.DrawImage(bmp.get(), 0, 0);
        EndPaint(hwnd, &ps);
        return 0;
      }
      case WM_MOUSEMOVE: {
        int x = static_cast<short>(LOWORD(lp));
        int y = static_cast<short>(HIWORD(lp));
        int hit = HitTestList(self->modal_hits_, x, y);
        if (hit != self->hover_modal_) {
          self->hover_modal_ = hit;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
      }
      case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && self->hover_modal_ != MHIT_NONE) {
          SetCursor(LoadCursor(nullptr, IDC_HAND));
          return TRUE;
        }
        break;
      case WM_LBUTTONDOWN: {
        int x = static_cast<short>(LOWORD(lp));
        int y = static_cast<short>(HIWORD(lp));
        self->OnModalClick(hwnd, HitTestList(self->modal_hits_, x, y));
        return 0;
      }
      case WM_CHAR: {
        if (self->token_focused_) {
          wchar_t ch = static_cast<wchar_t>(wp);
          if (ch == 8) {  // Backspace
            if (!self->hf_token_input_.empty()) self->hf_token_input_.pop_back();
          } else if (ch == 22) {  // Ctrl+V
            std::string clip = self->ReadClipboardTextUtf8();
            if (!clip.empty()) self->hf_token_input_ = clip;
          } else if (ch >= 32 && ch < 127) {
            self->hf_token_input_.push_back(static_cast<char>(ch));
          }
          InvalidateRect(hwnd, nullptr, FALSE);
          return 0;
        }
        break;
      }
      case WM_CLOSE:
        EnableWindow(self->hwnd_main_, TRUE);
        DestroyWindow(hwnd);
        return 0;
      case WM_DESTROY:
        EnableWindow(self->hwnd_main_, TRUE);
        self->hwnd_modal_ = nullptr;
        self->hover_modal_ = MHIT_NONE;
        InvalidateRect(self->hwnd_main_, nullptr, FALSE);
        SetForegroundWindow(self->hwnd_main_);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
  }

  void PickModelZipModal(HWND modal_hwnd, AsrLang lang) {
    wchar_t fbuf[2048] = {0};
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = modal_hwnd;
    ofn.lpstrFilter = L"VoxNexus Model ZIP (*.zip)\0*.zip\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fbuf;
    ofn.nMaxFile = 2047;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
      bool ok = ImportZipForLang(lang, WideToUtf8(fbuf), &modal_feedback_);
      if (ok && lang == selected_lang_) {
        PreloadActiveModelAsync();
      }
      InvalidateRect(modal_hwnd, nullptr, FALSE);
      InvalidateRect(hwnd_main_, nullptr, FALSE);
    }
  }

  void PickModelFolderModal(HWND modal_hwnd, AsrLang lang) {
    BROWSEINFOW bi;
    memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = modal_hwnd;
    bi.lpszTitle = L"Select Unzipped VoxNexus-ASR Model Folder";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
      wchar_t pbuf[2048] = {0};
      if (SHGetPathFromIDListW(pidl, pbuf)) {
        bool ok = ImportFolderForLang(lang, WideToUtf8(pbuf), &modal_feedback_);
        if (ok && lang == selected_lang_) {
          PreloadActiveModelAsync();
        }
      }
      CoTaskMemFree(pidl);
      InvalidateRect(modal_hwnd, nullptr, FALSE);
      InvalidateRect(hwnd_main_, nullptr, FALSE);
    }
  }

  void OnModalClick(HWND modal_hwnd, int hit) {
    token_focused_ = (hit == MHIT_TOKEN_BOX);
    switch (hit) {
      case MHIT_DONE:
        SendMessageW(modal_hwnd, WM_CLOSE, 0, 0);
        return;
      case MHIT_OPEN_HF:
        ShellExecuteW(modal_hwnd, L"open", kHfOrgUrlW, nullptr, nullptr, SW_SHOWNORMAL);
        break;
      case MHIT_OPEN_COMM:
        ShellExecuteW(modal_hwnd, L"open", kCommercialUrlW, nullptr, nullptr, SW_SHOWNORMAL);
        break;
      case MHIT_ZIP_ZH:
        PickModelZipModal(modal_hwnd, AsrLang::kZh);
        break;
      case MHIT_ZIP_EN:
        PickModelZipModal(modal_hwnd, AsrLang::kEn);
        break;
      case MHIT_PASTE_TOK: {
        std::string clip = ReadClipboardTextUtf8();
        if (!clip.empty()) {
          hf_token_input_ = clip;
          modal_feedback_ = "Pasted Hugging Face token from clipboard.";
        }
        break;
      }
      case MHIT_DL_ZH:
      case MHIT_DL_EN: {
        AsrLang lang = (hit == MHIT_DL_ZH) ? AsrLang::kZh : AsrLang::kEn;
        modal_feedback_ = "Downloading via WinHTTP from huggingface.co/voxnexusai ...";
        InvalidateRect(modal_hwnd, nullptr, FALSE);
        UpdateWindow(modal_hwnd);
        bool ok = DownloadWithHfToken(lang, hf_token_input_, &modal_feedback_);
        if (ok && lang == selected_lang_) {
          PreloadActiveModelAsync();
        }
        InvalidateRect(hwnd_main_, nullptr, FALSE);
        break;
      }
      case MHIT_DIR_ZH:
        PickModelFolderModal(modal_hwnd, AsrLang::kZh);
        break;
      case MHIT_DIR_EN:
        PickModelFolderModal(modal_hwnd, AsrLang::kEn);
        break;
      case MHIT_OPEN_DROP: {
        MkdirRecursiveUtf8(model_root_);
        ShellExecuteW(modal_hwnd, L"open", Utf8ToWide(model_root_).c_str(),
                      nullptr, nullptr, SW_SHOWNORMAL);
        modal_feedback_ = "Opened local drop folder: " + model_root_;
        break;
      }
      case MHIT_RESCAN:
        ScanLocalDropFolders(&modal_feedback_);
        InvalidateRect(hwnd_main_, nullptr, FALSE);
        break;
      case MHIT_CLEAR_MODELS:
        ClearInstalledModels(&modal_feedback_);
        InvalidateRect(hwnd_main_, nullptr, FALSE);
        break;
      default:
        break;
    }
    InvalidateRect(modal_hwnd, nullptr, FALSE);
  }

 private:
  HINSTANCE hinst_ = nullptr;
  HWND hwnd_main_ = nullptr;
  HWND hwnd_modal_ = nullptr;
  CliOptions cli_;

  std::string exe_dir_;
  std::vector<std::string> resource_dirs_;
  std::string model_root_;

  std::unique_ptr<Gdiplus::FontFamily> ui_font_;
  std::unique_ptr<Gdiplus::FontFamily> mono_font_;
  std::unique_ptr<Gdiplus::Bitmap> logo_bmp_;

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

  std::atomic<bool> mem_metric_calibrated_{false};
  std::atomic<bool> use_private_usage_{true};
  std::atomic<bool> engine_loaded_{false};
  std::atomic<double> ui_shell_mb_{0.0};
  std::atomic<bool> busy_{false};
  std::atomic<bool> mic_running_{false};
  std::atomic<bool> shutting_down_{false};
  HWAVEIN hwave_in_ = nullptr;
  HANDLE mic_event_ = nullptr;
  std::thread mic_thread_;

  TelemetrySnapshot telemetry_;
  uint64_t prev_host_busy_ticks_ = 0;
  uint64_t prev_host_total_ticks_ = 0;
  uint64_t prev_monotonic_ns_ = 0;
  uint64_t prev_proc_cpu_ns_ = 0;
  double latest_sys_cpu_other_pct_ = 0.0;

  std::string current_transcript_;
  std::string tx_source_tag_ = "Idle";
  std::string footer_status_ = "Ready for 100% local on-device speech recognition";

  std::string hf_token_input_;
  std::string modal_feedback_;
  bool token_focused_ = false;

  std::vector<HitTarget> main_hits_;
  std::vector<HitTarget> modal_hits_;
  int hover_main_ = HIT_NONE;
  int hover_modal_ = MHIT_NONE;
};

CliOptions ParseCommandLineWide() {
  CliOptions opt;
  int argc = 0;
  LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) return opt;

  for (int i = 1; i < argc; ++i) {
    std::string a = WideToUtf8(argv[i]);
    auto next = [&]() -> std::string {
      return (i + 1 < argc) ? WideToUtf8(argv[++i]) : std::string();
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
    }
  }
  LocalFree(argv);
  return opt;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  Gdiplus::GdiplusStartupInput gdiplusStartupInput;
  ULONG_PTR gdiplusToken = 0;
  Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);

  int rc = 0;
  {
    CliOptions cli = ParseCommandLineWide();
    OpenAsrWinApp app(hInstance, cli);
    if (!app.CreateMainWindow(nCmdShow)) {
      rc = 1;
    } else {
      MSG msg;
      while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      rc = app.exit_code();
    }
  }

  Gdiplus::GdiplusShutdown(gdiplusToken);
  CoUninitialize();
  return rc;
}
