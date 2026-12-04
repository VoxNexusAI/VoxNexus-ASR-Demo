// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

#include "AppleSysHelpers.h"

#include <errno.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/vm_page_size.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

static void vn_set_err(char *buf, size_t cap, const char *fmt, ...) {
    if (!buf || cap == 0) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, cap, fmt, args);
    va_end(args);
}

static uint16_t vn_read_u16_le(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t vn_read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

double vn_mach_phys_footprint_mb(void) {
    task_vm_info_data_t vm_info;
    memset(&vm_info, 0, sizeof(vm_info));
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    kern_return_t kr = task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm_info, &count);
    if (kr != KERN_SUCCESS) {
        return 0.0;
    }
    return (double)vm_info.phys_footprint / (1024.0 * 1024.0);
}

double vn_mach_process_cpu_percent(void) {
    thread_act_array_t thread_list = NULL;
    mach_msg_type_number_t thread_count = 0;
    kern_return_t kr = task_threads(mach_task_self(), &thread_list, &thread_count);
    if (kr != KERN_SUCCESS || thread_list == NULL) {
        return 0.0;
    }

    double total_cpu = 0.0;
    for (mach_msg_type_number_t i = 0; i < thread_count; ++i) {
        thread_basic_info_data_t th_info;
        memset(&th_info, 0, sizeof(th_info));
        mach_msg_type_number_t th_info_count = THREAD_BASIC_INFO_COUNT;
        kern_return_t tkr = thread_info(
            thread_list[i],
            THREAD_BASIC_INFO,
            (thread_info_t)&th_info,
            &th_info_count
        );
        if (tkr == KERN_SUCCESS && (th_info.flags & TH_FLAGS_IDLE) == 0) {
            total_cpu += ((double)th_info.cpu_usage * 100.0) / (double)TH_USAGE_SCALE;
        }
        mach_port_deallocate(mach_task_self(), thread_list[i]);
    }

    vm_deallocate(
        mach_task_self(),
        (vm_address_t)thread_list,
        (vm_size_t)thread_count * sizeof(thread_act_t)
    );
    return total_cpu;
}

int vn_sys_logical_cores(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return (n > 0) ? (int)n : 1;
}

uint64_t vn_monotonic_ns(void) {
    return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
}

uint64_t vn_mach_process_cpu_time_ns(void) {
    static mach_timebase_info_data_t s_tb = {0, 0};
    if (s_tb.denom == 0) {
        mach_timebase_info(&s_tb);
        if (s_tb.denom == 0) {
            s_tb.numer = 1;
            s_tb.denom = 1;
        }
    }
    task_absolutetime_info_data_t info;
    memset(&info, 0, sizeof(info));
    mach_msg_type_number_t count = TASK_ABSOLUTETIME_INFO_COUNT;
    kern_return_t kr = task_info(mach_task_self(), TASK_ABSOLUTETIME_INFO, (task_info_t)&info, &count);
    if (kr != KERN_SUCCESS) {
        return 0;
    }
    uint64_t total_mach = info.total_user + info.total_system;
    return (total_mach / s_tb.denom) * s_tb.numer + ((total_mach % s_tb.denom) * s_tb.numer) / s_tb.denom;
}

void vn_mach_host_cpu_ticks(uint64_t *busy_ticks, uint64_t *total_ticks) {
    if (!busy_ticks || !total_ticks) {
        return;
    }
    *busy_ticks = 0;
    *total_ticks = 0;

    mach_port_t host = mach_host_self();
    natural_t cpu_count = 0;
    processor_info_array_t info = NULL;
    mach_msg_type_number_t msg_count = 0;
    kern_return_t kr = host_processor_info(
        host,
        PROCESSOR_CPU_LOAD_INFO,
        &cpu_count,
        &info,
        &msg_count
    );
    if (kr == KERN_SUCCESS && info != NULL) {
        processor_cpu_load_info_t load = (processor_cpu_load_info_t)info;
        for (natural_t i = 0; i < cpu_count; ++i) {
            uint64_t u = load[i].cpu_ticks[CPU_STATE_USER];
            uint64_t s = load[i].cpu_ticks[CPU_STATE_SYSTEM];
            uint64_t n = load[i].cpu_ticks[CPU_STATE_NICE];
            uint64_t id = load[i].cpu_ticks[CPU_STATE_IDLE];
            *busy_ticks += (u + s + n);
            *total_ticks += (u + s + n + id);
        }
        vm_deallocate(mach_task_self(), (vm_address_t)info, (vm_size_t)msg_count * sizeof(integer_t));
    } else {
        // Fallback for sandboxed physical iOS devices where host_processor_info returns KERN_NO_ACCESS
        host_cpu_load_info_data_t hload;
        memset(&hload, 0, sizeof(hload));
        mach_msg_type_number_t hcnt = HOST_CPU_LOAD_INFO_COUNT;
        if (host_statistics(host, HOST_CPU_LOAD_INFO, (host_info_t)&hload, &hcnt) == KERN_SUCCESS) {
            uint64_t u = hload.cpu_ticks[CPU_STATE_USER];
            uint64_t s = hload.cpu_ticks[CPU_STATE_SYSTEM];
            uint64_t n = hload.cpu_ticks[CPU_STATE_NICE];
            uint64_t id = hload.cpu_ticks[CPU_STATE_IDLE];
            *busy_ticks = (u + s + n);
            *total_ticks = (u + s + n + id);
        }
    }
    if (host != MACH_PORT_NULL) {
        mach_port_deallocate(mach_task_self(), host);
    }
}

void vn_mach_system_memory_gb(double *used_gb, double *total_gb) {
    if (!used_gb || !total_gb) {
        return;
    }
    *used_gb = 0.0;
    *total_gb = 0.0;

    uint64_t memsize = 0;
    size_t len = sizeof(memsize);
    if (sysctlbyname("hw.memsize", &memsize, &len, NULL, 0) == 0 && memsize > 0) {
        *total_gb = (double)memsize / (1024.0 * 1024.0 * 1024.0);
    }

    mach_port_t host = mach_host_self();
    vm_size_t page_size = 0;
    host_page_size(host, &page_size);
    if (page_size == 0) {
        page_size = vm_kernel_page_size > 0 ? vm_kernel_page_size : 4096;
    }

    vm_statistics64_data_t vm_stat;
    memset(&vm_stat, 0, sizeof(vm_stat));
    mach_msg_type_number_t vm_cnt = HOST_VM_INFO64_COUNT;
    if (host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vm_stat, &vm_cnt) == KERN_SUCCESS) {
        int64_t app_pages = (int64_t)vm_stat.internal_page_count - (int64_t)vm_stat.purgeable_count;
        if (app_pages < 0) {
            app_pages = 0;
        }
        uint64_t used_pages = (uint64_t)app_pages
                            + (uint64_t)vm_stat.wire_count
                            + (uint64_t)vm_stat.compressor_page_count;
        *used_gb = ((double)used_pages * (double)page_size) / (1024.0 * 1024.0 * 1024.0);
        if (*total_gb > 0.0 && *used_gb > *total_gb) {
            *used_gb = *total_gb;
        }
    }
    if (host != MACH_PORT_NULL) {
        mach_port_deallocate(mach_task_self(), host);
    }
}

static int vn_mkdir_p(const char *dir_path) {
    if (!dir_path || dir_path[0] == '\0') {
        return -1;
    }
    char tmp[2048];
    size_t len = strlen(dir_path);
    if (len >= sizeof(tmp)) {
        return -1;
    }
    memcpy(tmp, dir_path, len + 1);
    if (len > 1 && tmp[len - 1] == '/') {
        tmp[len - 1] = '\0';
    }
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return -1;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

static int vn_has_traversal_segment(const char *entry_name, size_t len) {
    if (len == 0) {
        return 1;
    }
    if (entry_name[0] == '/' || entry_name[0] == '\\') {
        return 1;
    }
    size_t seg_start = 0;
    for (size_t i = 0; i <= len; ++i) {
        char c = (i < len) ? entry_name[i] : '/';
        if (c == '\0' && i < len) {
            return 1;
        }
        if (c == '/' || c == '\\') {
            size_t seg_len = i - seg_start;
            if (seg_len == 2 &&
                entry_name[seg_start] == '.' &&
                entry_name[seg_start + 1] == '.') {
                return 1;
            }
            seg_start = i + 1;
        }
    }
    return 0;
}

static int vn_is_ignored_metadata(const char *entry_name, const char *base_name) {
    if (strncmp(entry_name, "__MACOSX/", 9) == 0 || strstr(entry_name, "/__MACOSX/") != NULL) {
        return 1;
    }
    if (strcmp(base_name, ".DS_Store") == 0 || strncmp(base_name, "._", 2) == 0) {
        return 1;
    }
    return 0;
}

int vn_extract_zip_archive(const char *zip_path, const char *dest_dir, char *err_buf, size_t err_cap) {
    if (err_buf && err_cap > 0) {
        err_buf[0] = '\0';
    }
    if (!zip_path || !dest_dir) {
        vn_set_err(err_buf, err_cap, "Invalid NULL path argument.");
        return -1;
    }
    if (vn_mkdir_p(dest_dir) != 0) {
        vn_set_err(err_buf, err_cap, "Failed to create destination directory: %s", dest_dir);
        return -2;
    }

    FILE *fp = fopen(zip_path, "rb");
    if (!fp) {
        vn_set_err(err_buf, err_cap, "Unable to open ZIP archive: %s", zip_path);
        return -3;
    }

    if (fseeko(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        vn_set_err(err_buf, err_cap, "Failed to seek to end of ZIP archive.");
        return -4;
    }
    off_t file_size = ftello(fp);
    if (file_size < 22) {
        fclose(fp);
        vn_set_err(err_buf, err_cap, "File is too small to be a valid ZIP archive.");
        return -5;
    }

    size_t tail_len = (file_size > 65557) ? 65557 : (size_t)file_size;
    uint8_t *tail_buf = (uint8_t *)malloc(tail_len);
    if (!tail_buf) {
        fclose(fp);
        vn_set_err(err_buf, err_cap, "Out of memory reading ZIP central directory.");
        return -6;
    }

    if (fseeko(fp, file_size - (off_t)tail_len, SEEK_SET) != 0 ||
        fread(tail_buf, 1, tail_len, fp) != tail_len) {
        free(tail_buf);
        fclose(fp);
        vn_set_err(err_buf, err_cap, "Failed to read ZIP End of Central Directory.");
        return -7;
    }

    ssize_t eocd_pos = -1;
    for (ssize_t i = (ssize_t)tail_len - 22; i >= 0; --i) {
        if (tail_buf[i] == 0x50 &&
            tail_buf[i + 1] == 0x4b &&
            tail_buf[i + 2] == 0x05 &&
            tail_buf[i + 3] == 0x06) {
            uint16_t comment_len = vn_read_u16_le(tail_buf + i + 20);
            if ((size_t)i + 22 + (size_t)comment_len <= tail_len) {
                eocd_pos = i;
                break;
            }
        }
    }

    if (eocd_pos < 0) {
        free(tail_buf);
        fclose(fp);
        vn_set_err(err_buf, err_cap, "Valid ZIP End of Central Directory signature not found.");
        return -8;
    }

    uint16_t total_entries = vn_read_u16_le(tail_buf + eocd_pos + 10);
    uint32_t cd_size = vn_read_u32_le(tail_buf + eocd_pos + 12);
    uint32_t cd_offset = vn_read_u32_le(tail_buf + eocd_pos + 16);
    free(tail_buf);

    if ((off_t)cd_offset + (off_t)cd_size > file_size || cd_size == 0 || total_entries == 0) {
        fclose(fp);
        vn_set_err(err_buf, err_cap, "Corrupt or empty ZIP Central Directory header.");
        return -9;
    }

    uint8_t *cd_buf = (uint8_t *)malloc(cd_size);
    if (!cd_buf) {
        fclose(fp);
        vn_set_err(err_buf, err_cap, "Out of memory reading Central Directory (%u bytes).", cd_size);
        return -10;
    }

    if (fseeko(fp, (off_t)cd_offset, SEEK_SET) != 0 ||
        fread(cd_buf, 1, cd_size, fp) != cd_size) {
        free(cd_buf);
        fclose(fp);
        vn_set_err(err_buf, err_cap, "Failed reading ZIP Central Directory entries.");
        return -11;
    }

    const size_t chunk_cap = 65536;
    uint8_t *in_chunk = (uint8_t *)malloc(chunk_cap);
    uint8_t *out_chunk = (uint8_t *)malloc(chunk_cap);
    if (!in_chunk || !out_chunk) {
        free(in_chunk);
        free(out_chunk);
        free(cd_buf);
        fclose(fp);
        vn_set_err(err_buf, err_cap, "Out of memory allocating decompression buffers.");
        return -12;
    }

    int extracted_count = 0;
    size_t pos = 0;

    for (uint16_t idx = 0; idx < total_entries; ++idx) {
        if (pos + 46 > cd_size || vn_read_u32_le(cd_buf + pos) != 0x02014b50u) {
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(err_buf, err_cap, "Invalid Central Directory entry header at index %u.", idx);
            return -13;
        }

        uint16_t gp_flags = vn_read_u16_le(cd_buf + pos + 8);
        uint16_t comp_method = vn_read_u16_le(cd_buf + pos + 10);
        uint32_t expected_crc = vn_read_u32_le(cd_buf + pos + 16);
        uint32_t comp_size = vn_read_u32_le(cd_buf + pos + 20);
        uint32_t uncomp_size = vn_read_u32_le(cd_buf + pos + 24);
        uint16_t name_len = vn_read_u16_le(cd_buf + pos + 28);
        uint16_t extra_len = vn_read_u16_le(cd_buf + pos + 30);
        uint16_t comment_len = vn_read_u16_le(cd_buf + pos + 32);
        uint32_t local_hdr_off = vn_read_u32_le(cd_buf + pos + 42);

        size_t next_pos = pos + 46 + (size_t)name_len + (size_t)extra_len + (size_t)comment_len;
        if (next_pos > cd_size || name_len == 0 || name_len >= 1024) {
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(err_buf, err_cap, "Malformed entry filename length in ZIP archive.");
            return -14;
        }

        if ((gp_flags & 0x0001u) != 0) {
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(err_buf, err_cap, "Encrypted ZIP entries are not supported.");
            return -15;
        }

        char entry_name[1024];
        memcpy(entry_name, cd_buf + pos + 46, name_len);
        entry_name[name_len] = '\0';
        pos = next_pos;

        // Skip directory entries
        if (entry_name[name_len - 1] == '/' || entry_name[name_len - 1] == '\\') {
            continue;
        }

        // Reject Zip-Slip path traversal
        if (vn_has_traversal_segment(entry_name, name_len)) {
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(err_buf, err_cap, "Rejected unsafe path in ZIP archive: %s", entry_name);
            return -16;
        }

        const char *slash1 = strrchr(entry_name, '/');
        const char *slash2 = strrchr(entry_name, '\\');
        const char *slash = slash1 > slash2 ? slash1 : slash2;
        const char *base_name = slash ? (slash + 1) : entry_name;
        if (base_name[0] == '\0' || strcmp(base_name, ".") == 0 || strcmp(base_name, "..") == 0) {
            continue;
        }
        if (vn_is_ignored_metadata(entry_name, base_name)) {
            continue;
        }

        uint8_t lfh[30];
        if (fseeko(fp, (off_t)local_hdr_off, SEEK_SET) != 0 ||
            fread(lfh, 1, 30, fp) != 30 ||
            vn_read_u32_le(lfh) != 0x04034b50u) {
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(err_buf, err_cap, "Invalid Local File Header for entry: %s", base_name);
            return -17;
        }

        uint16_t lfh_name_len = vn_read_u16_le(lfh + 26);
        uint16_t lfh_extra_len = vn_read_u16_le(lfh + 28);
        off_t data_offset = (off_t)local_hdr_off + 30 + (off_t)lfh_name_len + (off_t)lfh_extra_len;
        if (data_offset + (off_t)comp_size > file_size || fseeko(fp, data_offset, SEEK_SET) != 0) {
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(err_buf, err_cap, "Truncated compressed payload for entry: %s", base_name);
            return -18;
        }

        char out_path[2048];
        int written_len = snprintf(out_path, sizeof(out_path), "%s/%s", dest_dir, base_name);
        if (written_len <= 0 || (size_t)written_len >= sizeof(out_path)) {
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(err_buf, err_cap, "Destination file path exceeds buffer capacity.");
            return -19;
        }

        FILE *out_fp = fopen(out_path, "wb");
        if (!out_fp) {
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(err_buf, err_cap, "Cannot open output file for writing: %s", out_path);
            return -20;
        }

        uLong running_crc = crc32(0L, Z_NULL, 0);
        uint32_t total_out = 0;

        if (comp_method == 0) {
            uint32_t remaining = comp_size;
            while (remaining > 0) {
                size_t to_read = remaining > chunk_cap ? chunk_cap : (size_t)remaining;
                if (fread(in_chunk, 1, to_read, fp) != to_read ||
                    fwrite(in_chunk, 1, to_read, out_fp) != to_read) {
                    fclose(out_fp);
                    free(in_chunk);
                    free(out_chunk);
                    free(cd_buf);
                    fclose(fp);
                    vn_set_err(err_buf, err_cap, "I/O error extracting stored entry: %s", base_name);
                    return -21;
                }
                running_crc = crc32(running_crc, in_chunk, (uInt)to_read);
                total_out += (uint32_t)to_read;
                remaining -= (uint32_t)to_read;
            }
        } else if (comp_method == 8) {
            z_stream strm;
            memset(&strm, 0, sizeof(strm));
            if (inflateInit2(&strm, -MAX_WBITS) != Z_OK) {
                fclose(out_fp);
                free(in_chunk);
                free(out_chunk);
                free(cd_buf);
                fclose(fp);
                vn_set_err(err_buf, err_cap, "zlib inflateInit2 failed for entry: %s", base_name);
                return -22;
            }

            uint32_t remaining = comp_size;
            int zret = Z_OK;
            while (remaining > 0 || strm.avail_in > 0) {
                if (strm.avail_in == 0 && remaining > 0) {
                    size_t to_read = remaining > chunk_cap ? chunk_cap : (size_t)remaining;
                    if (fread(in_chunk, 1, to_read, fp) != to_read) {
                        inflateEnd(&strm);
                        fclose(out_fp);
                        free(in_chunk);
                        free(out_chunk);
                        free(cd_buf);
                        fclose(fp);
                        vn_set_err(err_buf, err_cap, "Unexpected EOF reading deflated entry: %s", base_name);
                        return -23;
                    }
                    strm.next_in = in_chunk;
                    strm.avail_in = (uInt)to_read;
                    remaining -= (uint32_t)to_read;
                }

                strm.next_out = out_chunk;
                strm.avail_out = (uInt)chunk_cap;
                zret = inflate(&strm, Z_NO_FLUSH);
                if (zret != Z_OK && zret != Z_STREAM_END) {
                    inflateEnd(&strm);
                    fclose(out_fp);
                    free(in_chunk);
                    free(out_chunk);
                    free(cd_buf);
                    fclose(fp);
                    vn_set_err(err_buf, err_cap, "zlib inflate error (%d) on entry: %s", zret, base_name);
                    return -24;
                }

                size_t have = chunk_cap - (size_t)strm.avail_out;
                if (have > 0) {
                    if (fwrite(out_chunk, 1, have, out_fp) != have) {
                        inflateEnd(&strm);
                        fclose(out_fp);
                        free(in_chunk);
                        free(out_chunk);
                        free(cd_buf);
                        fclose(fp);
                        vn_set_err(err_buf, err_cap, "Disk write error extracting entry: %s", base_name);
                        return -25;
                    }
                    running_crc = crc32(running_crc, out_chunk, (uInt)have);
                    total_out += (uint32_t)have;
                }

                if (zret == Z_STREAM_END) {
                    break;
                }
            }
            inflateEnd(&strm);
        } else {
            fclose(out_fp);
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(err_buf, err_cap, "Unsupported ZIP compression method (%u) on entry: %s", comp_method, base_name);
            return -26;
        }

        fclose(out_fp);

        if (total_out != uncomp_size || (uint32_t)running_crc != expected_crc) {
            free(in_chunk);
            free(out_chunk);
            free(cd_buf);
            fclose(fp);
            vn_set_err(
                err_buf,
                err_cap,
                "CRC-32 or size mismatch for %s (got %u bytes / 0x%08x, expected %u bytes / 0x%08x).",
                base_name,
                total_out,
                (uint32_t)running_crc,
                uncomp_size,
                expected_crc
            );
            return -27;
        }

        extracted_count += 1;
    }

    free(in_chunk);
    free(out_chunk);
    free(cd_buf);
    fclose(fp);

    if (extracted_count == 0) {
        vn_set_err(err_buf, err_cap, "No regular model files found inside ZIP archive.");
        return -28;
    }
    return extracted_count;
}

float vn_infer_blank_penalty(const char *tokens_path) {
    if (!tokens_path) {
        return 0.0f;
    }
    FILE *fp = fopen(tokens_path, "rb");
    if (!fp) {
        return 0.0f;
    }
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
