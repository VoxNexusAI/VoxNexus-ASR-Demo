// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

#ifndef APPLE_SYS_HELPERS_H
#define APPLE_SYS_HELPERS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Returns current process physical memory footprint in MiB via Mach TASK_VM_INFO.
double vn_mach_phys_footprint_mb(void);

/// Returns instantaneous summed process CPU usage percentage across active Mach threads.
double vn_mach_process_cpu_percent(void);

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
