/*
 * Copyright (c) 2026 VoxNexus
 * Licensed under the Apache License, Version 2.0
 */

#ifndef VOXNEXUS_WINDOWS_MINIZ_TINF_H_
#define VOXNEXUS_WINDOWS_MINIZ_TINF_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pure-C RFC 1951 raw DEFLATE decompressor (zero external zlib DLL dependency).
 * Returns 0 on success (setting *dest_len to exact decompressed byte count),
 * or a negative error code on corrupt bitstream / insufficient output capacity.
 */
int vn_tinf_uncompress(void *dest,
                       size_t *dest_len,
                       const void *source,
                       size_t source_len);

/*
 * Computes IEEE 802.3 CRC-32 checksum over buf[0..len-1].
 * Pass crc = 0 for initial call.
 */
uint32_t vn_crc32_compute(uint32_t crc, const uint8_t *buf, size_t len);

/*
 * Extracts all regular files from a single-file model .zip bundle into dest_dir
 * (UTF-8 path, converted to UTF-16 on Win32), verifying CRC-32 and rejecting
 * Zip-Slip path traversal ("..", leading '/' or '\\', drive letters, encrypted
 * entries, or macOS metadata).
 */
int vn_extract_zip_utf8(const char *zip_path_utf8,
                        const char *dest_dir_utf8,
                        char *err_buf,
                        size_t err_cap);

/*
 * Inspects tokens.txt (UTF-8 path) for UTF-8 CJK ideographs and returns the
 * recommended transducer blank_penalty (0.6f for CJK, 0.0f for English/BPE).
 */
float vn_infer_blank_penalty_utf8(const char *tokens_path_utf8);

#ifdef __cplusplus
}
#endif

#endif  /* VOXNEXUS_WINDOWS_MINIZ_TINF_H_ */
