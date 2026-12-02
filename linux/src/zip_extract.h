/*
 * Copyright (c) 2026 VoxNexus
 * Licensed under the Apache License, Version 2.0
 */

#ifndef VOXNEXUS_LINUX_ZIP_EXTRACT_H_
#define VOXNEXUS_LINUX_ZIP_EXTRACT_H_

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Safely extracts all regular files from a single-file model .zip bundle into
 * dest_dir (flattened to basename), verifying CRC-32 checksums via <zlib.h>
 * and rejecting Zip-Slip path traversal ("..", leading '/', '\\', encrypted
 * entries, or macOS resource-fork metadata).
 *
 * Returns the positive count of extracted files on success, or a negative
 * error code with a human-readable message written to err_buf.
 */
int vn_extract_zip_archive(const char *zip_path,
                           const char *dest_dir,
                           char *err_buf,
                           size_t err_cap);

/*
 * Inspects tokens.txt for UTF-8 CJK ideographs and returns the recommended
 * transducer blank_penalty (0.6f for Chinese/CJK models, 0.0f for English/BPE).
 */
float vn_infer_blank_penalty(const char *tokens_path);

#ifdef __cplusplus
}
#endif

#endif  /* VOXNEXUS_LINUX_ZIP_EXTRACT_H_ */
