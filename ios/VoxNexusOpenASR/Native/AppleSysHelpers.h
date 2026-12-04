// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

#ifndef APPLE_SYS_HELPERS_H
#define APPLE_SYS_HELPERS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Returns current process physical memory footprint in MiB via Mach TASK_VM_INFO.
double vn_mach_phys_footprint_mb(void);

/// Returns instantaneous summed process CPU usage percentage across active Mach threads.
double vn_mach_process_cpu_percent(void);

/// Returns online logical CPU core count (>= 1).
int vn_sys_logical_cores(void);

/// Returns monotonic raw wall-clock timestamp in nanoseconds.
uint64_t vn_monotonic_ns(void);

/// Returns cumulative process CPU time (user + system) in nanoseconds via TASK_ABSOLUTETIME_INFO.
uint64_t vn_mach_process_cpu_time_ns(void);

/// Reads cumulative host-wide CPU busy ticks (user + system + nice) and total ticks across all cores.
void vn_mach_host_cpu_ticks(uint64_t *busy_ticks, uint64_t *total_ticks);

/// Reads system-wide RAM usage and total physical RAM in GiB (Activity Monitor formula).
void vn_mach_system_memory_gb(double *used_gb, double *total_gb);

/// Extracts regular files from a standard .zip archive into dest_dir using zlib Central Directory parsing.
/// Rejects path traversal ("..") and skips __MACOSX / AppleDouble metadata entries.
/// Returns the number of extracted files (> 0) on success, or a negative error code on failure.
int vn_extract_zip_archive(const char *zip_path, const char *dest_dir, char *err_buf, size_t err_cap);

/// Infers recommended transducer blank_penalty from tokens.txt (0.6f for CJK vocab, 0.0f for BPE).
float vn_infer_blank_penalty(const char *tokens_path);

#ifdef __cplusplus
}
#endif

#endif // APPLE_SYS_HELPERS_H
