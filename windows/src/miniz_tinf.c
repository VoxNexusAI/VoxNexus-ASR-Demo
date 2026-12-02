/*
 * Copyright (c) 2026 VoxNexus
 * Licensed under the Apache License, Version 2.0
 *
 * Self-contained pure-C RFC 1951 DEFLATE decompressor + Zip-Slip-safe ZIP
 * Central Directory extractor with Win32 UTF-16 file I/O support.
 */

#define _FILE_OFFSET_BITS 64

#include "miniz_tinf.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <direct.h>
#include <windows.h>
#endif

static void vn_set_err(char *buf, size_t cap, const char *fmt, ...) {
  if (!buf || cap == 0) return;
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, cap, fmt, args);
  va_end(args);
}

static uint16_t vn_u16_le(const uint8_t *p) {
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t vn_u32_le(const uint8_t *p) {
  return (uint32_t)p[0] |
         ((uint32_t)p[1] << 8) |
         ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

uint32_t vn_crc32_compute(uint32_t crc, const uint8_t *buf, size_t len) {
  static uint32_t table[256];
  static int table_init = 0;
  if (!table_init) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      }
      table[i] = c;
    }
    table_init = 1;
  }
  uint32_t c = crc ^ 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) {
    c = table[(c ^ buf[i]) & 0xFFu] ^ (c >> 8);
  }
  return c ^ 0xFFFFFFFFu;
}

/* =========================================================================
 * Pure-C RFC 1951 Raw DEFLATE Decompressor
 * ========================================================================= */

typedef struct {
  uint16_t counts[16];
  uint16_t symbols[288];
  int max_sym;
} VnHuffTree;

typedef struct {
  const uint8_t *src;
  const uint8_t *src_end;
  uint32_t bitbuf;
  int bitcount;
  uint8_t *dst;
  uint8_t *dst_cur;
  uint8_t *dst_end;
} VnInflateState;

static void vn_build_fixed_trees(VnHuffTree *lt, VnHuffTree *dt) {
  int i;
  memset(lt, 0, sizeof(*lt));
  memset(dt, 0, sizeof(*dt));

  lt->counts[7] = 24;
  lt->counts[8] = 152;
  lt->counts[9] = 112;
  for (i = 0; i < 24; ++i) lt->symbols[i] = (uint16_t)(256 + i);
  for (i = 0; i < 144; ++i) lt->symbols[24 + i] = (uint16_t)i;
  for (i = 0; i < 8; ++i) lt->symbols[168 + i] = (uint16_t)(280 + i);
  for (i = 0; i < 112; ++i) lt->symbols[176 + i] = (uint16_t)(144 + i);
  lt->max_sym = 285;

  dt->counts[5] = 32;
  for (i = 0; i < 32; ++i) dt->symbols[i] = (uint16_t)i;
  dt->max_sym = 29;
}

static int vn_build_tree(VnHuffTree *t, const uint8_t *lengths, unsigned int num, int max_sym) {
  uint16_t offs[16];
  unsigned int i, sum = 0;
  memset(t->counts, 0, sizeof(t->counts));
  t->max_sym = max_sym;

  for (i = 0; i < num; ++i) {
    if (lengths[i] > 15) return -1;
    t->counts[lengths[i]]++;
  }
  t->counts[0] = 0;

  for (i = 0; i < 16; ++i) {
    offs[i] = (uint16_t)sum;
    sum += t->counts[i];
  }

  for (i = 0; i < num; ++i) {
    if (lengths[i]) {
      t->symbols[offs[lengths[i]]++] = (uint16_t)i;
    }
  }
  return 0;
}

static int vn_getbit(VnInflateState *s) {
  if (s->bitcount == 0) {
    if (s->src >= s->src_end) return -1;
    s->bitbuf = *s->src++;
    s->bitcount = 8;
  }
  int b = (int)(s->bitbuf & 1u);
  s->bitbuf >>= 1;
  s->bitcount--;
  return b;
}

static int vn_read_bits(VnInflateState *s, int num, uint32_t *out) {
  uint32_t val = 0;
  for (int i = 0; i < num; ++i) {
    int b = vn_getbit(s);
    if (b < 0) return -1;
    val |= ((uint32_t)b << i);
  }
  *out = val;
  return 0;
}

static int vn_decode_symbol(VnInflateState *s, const VnHuffTree *t) {
  int sum = 0, cur = 0, len = 0;
  do {
    int b = vn_getbit(s);
    if (b < 0) return -1;
    cur = (cur << 1) | b;
    len++;
    if (len > 15) return -1;
    int count = t->counts[len];
    if (cur - count < 0) {
      int sym = t->symbols[sum + cur];
      if (sym > t->max_sym) return -1;
      return sym;
    }
    cur -= count;
    sum += count;
  } while (1);
}

static int vn_inflate_block_data(VnInflateState *s, const VnHuffTree *lt, const VnHuffTree *dt) {
  static const uint16_t length_base[29] = {
      3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
      35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static const uint8_t length_bits[29] = {
      0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
      3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const uint16_t dist_base[30] = {
      1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
      257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
      8193, 12289, 16385, 24577};
  static const uint8_t dist_bits[30] = {
      0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
      7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

  for (;;) {
    int sym = vn_decode_symbol(s, lt);
    if (sym < 0) return -1;
    if (sym < 256) {
      if (s->dst_cur >= s->dst_end) return -2;
      *s->dst_cur++ = (uint8_t)sym;
    } else if (sym == 256) {
      return 0;
    } else {
      sym -= 257;
      if (sym >= 29) return -1;
      uint32_t extra = 0;
      if (vn_read_bits(s, length_bits[sym], &extra) != 0) return -1;
      size_t length = (size_t)length_base[sym] + (size_t)extra;

      int dist_sym = vn_decode_symbol(s, dt);
      if (dist_sym < 0 || dist_sym >= 30) return -1;
      uint32_t dist_extra = 0;
      if (vn_read_bits(s, dist_bits[dist_sym], &dist_extra) != 0) return -1;
      size_t offs = (size_t)dist_base[dist_sym] + (size_t)dist_extra;

      if (offs > (size_t)(s->dst_cur - s->dst)) return -1;
      if ((size_t)(s->dst_end - s->dst_cur) < length) return -2;

      const uint8_t *match = s->dst_cur - offs;
      for (size_t i = 0; i < length; ++i) {
        s->dst_cur[i] = match[i];
      }
      s->dst_cur += length;
    }
  }
}

static int vn_decode_dynamic_trees(VnInflateState *s, VnHuffTree *lt, VnHuffTree *dt) {
  static const uint8_t clcidx[19] = {
      16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  VnHuffTree code_tree;
  uint8_t lengths[288 + 32];
  uint32_t hlit = 0, hdist = 0, hclen = 0;

  if (vn_read_bits(s, 5, &hlit) != 0) return -1;
  if (vn_read_bits(s, 5, &hdist) != 0) return -1;
  if (vn_read_bits(s, 4, &hclen) != 0) return -1;
  hlit += 257;
  hdist += 1;
  hclen += 4;
  if (hlit > 286 || hdist > 30) return -1;

  memset(lengths, 0, 19);
  for (uint32_t i = 0; i < hclen; ++i) {
    uint32_t clen = 0;
    if (vn_read_bits(s, 3, &clen) != 0) return -1;
    lengths[clcidx[i]] = (uint8_t)clen;
  }

  if (vn_build_tree(&code_tree, lengths, 19, 18) != 0) return -1;

  uint32_t total = hlit + hdist;
  uint32_t idx = 0;
  while (idx < total) {
    int sym = vn_decode_symbol(s, &code_tree);
    if (sym < 0) return -1;
    if (sym < 16) {
      lengths[idx++] = (uint8_t)sym;
    } else if (sym == 16) {
      if (idx == 0) return -1;
      uint32_t rep = 0;
      if (vn_read_bits(s, 2, &rep) != 0) return -1;
      rep += 3;
      if (idx + rep > total) return -1;
      uint8_t prev = lengths[idx - 1];
      for (uint32_t k = 0; k < rep; ++k) lengths[idx++] = prev;
    } else if (sym == 17) {
      uint32_t rep = 0;
      if (vn_read_bits(s, 3, &rep) != 0) return -1;
      rep += 3;
      if (idx + rep > total) return -1;
      for (uint32_t k = 0; k < rep; ++k) lengths[idx++] = 0;
    } else if (sym == 18) {
      uint32_t rep = 0;
      if (vn_read_bits(s, 7, &rep) != 0) return -1;
      rep += 11;
      if (idx + rep > total) return -1;
      for (uint32_t k = 0; k < rep; ++k) lengths[idx++] = 0;
    } else {
      return -1;
    }
  }

  if (lengths[256] == 0) return -1;
  if (vn_build_tree(lt, lengths, hlit, (int)(hlit - 1)) != 0) return -1;
  if (vn_build_tree(dt, lengths + hlit, hdist, (int)(hdist - 1)) != 0) return -1;
  return 0;
}

static int vn_inflate_uncompressed_block(VnInflateState *s) {
  s->bitbuf = 0;
  s->bitcount = 0;
  if (s->src + 4 > s->src_end) return -1;
  uint16_t len = vn_u16_le(s->src);
  uint16_t inv_len = vn_u16_le(s->src + 2);
  s->src += 4;
  if ((uint32_t)(len ^ inv_len) != 0xFFFFu) return -1;
  if ((size_t)(s->src_end - s->src) < len) return -1;
  if ((size_t)(s->dst_end - s->dst_cur) < len) return -2;
  memcpy(s->dst_cur, s->src, len);
  s->src += len;
  s->dst_cur += len;
  return 0;
}

int vn_tinf_uncompress(void *dest,
                       size_t *dest_len,
                       const void *source,
                       size_t source_len) {
  if (!dest || !dest_len || (!source && source_len > 0)) return -1;
  VnInflateState s;
  s.src = (const uint8_t *)source;
  s.src_end = s.src + source_len;
  s.bitbuf = 0;
  s.bitcount = 0;
  s.dst = (uint8_t *)dest;
  s.dst_cur = s.dst;
  s.dst_end = s.dst + *dest_len;

  VnHuffTree fixed_lt, fixed_dt;
  vn_build_fixed_trees(&fixed_lt, &fixed_dt);

  uint32_t bfinal = 0;
  do {
    uint32_t btype = 0;
    if (vn_read_bits(&s, 1, &bfinal) != 0) return -1;
    if (vn_read_bits(&s, 2, &btype) != 0) return -1;

    int res = -1;
    if (btype == 0) {
      res = vn_inflate_uncompressed_block(&s);
    } else if (btype == 1) {
      res = vn_inflate_block_data(&s, &fixed_lt, &fixed_dt);
    } else if (btype == 2) {
      VnHuffTree dyn_lt, dyn_dt;
      if (vn_decode_dynamic_trees(&s, &dyn_lt, &dyn_dt) != 0) return -1;
      res = vn_inflate_block_data(&s, &dyn_lt, &dyn_dt);
    } else {
      return -1;
    }
    if (res != 0) return res;
  } while (!bfinal);

  *dest_len = (size_t)(s.dst_cur - s.dst);
  return 0;
}

/* =========================================================================
 * Cross-Platform File Helpers (UTF-8 API -> UTF-16 _wfopen on Windows)
 * ========================================================================= */

static FILE *vn_fopen_utf8(const char *path_utf8, const char *mode_ascii) {
#ifdef _WIN32
  wchar_t wpath[2048];
  wchar_t wmode[32];
  if (MultiByteToWideChar(CP_UTF8, 0, path_utf8, -1, wpath, 2048) <= 0) return NULL;
  if (MultiByteToWideChar(CP_UTF8, 0, mode_ascii, -1, wmode, 32) <= 0) return NULL;
  return _wfopen(wpath, wmode);
#else
  return fopen(path_utf8, mode_ascii);
#endif
}

static int vn_fseek64(FILE *fp, int64_t offset, int origin) {
#ifdef _WIN32
  return _fseeki64(fp, offset, origin);
#else
  return fseeko(fp, (off_t)offset, origin);
#endif
}

static int64_t vn_ftell64(FILE *fp) {
#ifdef _WIN32
  return _ftelli64(fp);
#else
  return (int64_t)ftello(fp);
#endif
}

static int vn_mkdir_single_utf8(const char *dir_utf8) {
#ifdef _WIN32
  wchar_t wdir[2048];
  if (MultiByteToWideChar(CP_UTF8, 0, dir_utf8, -1, wdir, 2048) <= 0) return -1;
  if (_wmkdir(wdir) == 0 || errno == EEXIST) return 0;
  DWORD attr = GetFileAttributesW(wdir);
  if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return 0;
  return -1;
#else
  if (mkdir(dir_utf8, 0755) == 0 || errno == EEXIST) return 0;
  return -1;
#endif
}

static int vn_mkdir_p_utf8(const char *dir_utf8) {
  if (!dir_utf8 || dir_utf8[0] == '\0') return -1;
  char tmp[2048];
  size_t len = strlen(dir_utf8);
  if (len >= sizeof(tmp)) return -1;
  memcpy(tmp, dir_utf8, len + 1);
  while (len > 1 && (tmp[len - 1] == '/' || tmp[len - 1] == '\\')) {
    tmp[--len] = '\0';
  }
  for (size_t i = 1; i < len; ++i) {
    if (tmp[i] == '/' || tmp[i] == '\\') {
      if (i == 2 && tmp[1] == ':') continue;
      char saved = tmp[i];
      tmp[i] = '\0';
      if (vn_mkdir_single_utf8(tmp) != 0) return -1;
      tmp[i] = saved;
    }
  }
  return vn_mkdir_single_utf8(tmp);
}

static int vn_has_traversal(const char *entry_name, size_t len) {
  if (len == 0) return 1;
  if (entry_name[0] == '/' || entry_name[0] == '\\') return 1;
  if (len >= 2 && entry_name[1] == ':') return 1;
  size_t seg_start = 0;
  for (size_t i = 0; i <= len; ++i) {
    char c = (i < len) ? entry_name[i] : '/';
    if (c == '\0' && i < len) return 1;
    if (c == '/' || c == '\\') {
      size_t seg_len = i - seg_start;
      if (seg_len == 2 && entry_name[seg_start] == '.' && entry_name[seg_start + 1] == '.') {
        return 1;
      }
      seg_start = i + 1;
    }
  }
  return 0;
}

static int vn_is_ignored_meta(const char *entry_name, const char *base_name) {
  if (strncmp(entry_name, "__MACOSX/", 9) == 0 || strstr(entry_name, "/__MACOSX/") != NULL) {
    return 1;
  }
  if (strcmp(base_name, ".DS_Store") == 0 || strncmp(base_name, "._", 2) == 0) {
    return 1;
  }
  return 0;
}

int vn_extract_zip_utf8(const char *zip_path_utf8,
                        const char *dest_dir_utf8,
                        char *err_buf,
                        size_t err_cap) {
  if (err_buf && err_cap > 0) err_buf[0] = '\0';
  if (!zip_path_utf8 || !dest_dir_utf8) {
    vn_set_err(err_buf, err_cap, "Invalid NULL path argument.");
    return -1;
  }
  if (vn_mkdir_p_utf8(dest_dir_utf8) != 0) {
    vn_set_err(err_buf, err_cap, "Failed to create destination folder: %s", dest_dir_utf8);
    return -2;
  }

  FILE *fp = vn_fopen_utf8(zip_path_utf8, "rb");
  if (!fp) {
    vn_set_err(err_buf, err_cap, "Unable to open ZIP archive: %s", zip_path_utf8);
    return -3;
  }

  if (vn_fseek64(fp, 0, SEEK_END) != 0) {
    fclose(fp);
    vn_set_err(err_buf, err_cap, "Failed seeking ZIP archive.");
    return -4;
  }
  int64_t file_size = vn_ftell64(fp);
  if (file_size < 22) {
    fclose(fp);
    vn_set_err(err_buf, err_cap, "File is too small to be a valid ZIP archive.");
    return -5;
  }

  size_t tail_len = (file_size > 65557) ? 65557 : (size_t)file_size;
  uint8_t *tail_buf = (uint8_t *)malloc(tail_len);
  if (!tail_buf) {
    fclose(fp);
    vn_set_err(err_buf, err_cap, "Out of memory reading EOCD.");
    return -6;
  }
  if (vn_fseek64(fp, file_size - (int64_t)tail_len, SEEK_SET) != 0 ||
      fread(tail_buf, 1, tail_len, fp) != tail_len) {
    free(tail_buf);
    fclose(fp);
    vn_set_err(err_buf, err_cap, "Failed reading ZIP End of Central Directory.");
    return -7;
  }

  long eocd_pos = -1;
  for (long i = (long)tail_len - 22; i >= 0; --i) {
    if (tail_buf[i] == 0x50 && tail_buf[i + 1] == 0x4b &&
        tail_buf[i + 2] == 0x05 && tail_buf[i + 3] == 0x06) {
      uint16_t comment_len = vn_u16_le(tail_buf + i + 20);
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

  uint16_t total_entries = vn_u16_le(tail_buf + eocd_pos + 10);
  uint32_t cd_size = vn_u32_le(tail_buf + eocd_pos + 12);
  uint32_t cd_offset = vn_u32_le(tail_buf + eocd_pos + 16);
  free(tail_buf);

  if ((int64_t)cd_offset + (int64_t)cd_size > file_size || cd_size == 0 || total_entries == 0) {
    fclose(fp);
    vn_set_err(err_buf, err_cap, "Corrupt ZIP Central Directory header.");
    return -9;
  }

  uint8_t *cd_buf = (uint8_t *)malloc(cd_size);
  if (!cd_buf) {
    fclose(fp);
    vn_set_err(err_buf, err_cap, "Out of memory allocating Central Directory.");
    return -10;
  }
  if (vn_fseek64(fp, (int64_t)cd_offset, SEEK_SET) != 0 ||
      fread(cd_buf, 1, cd_size, fp) != cd_size) {
    free(cd_buf);
    fclose(fp);
    vn_set_err(err_buf, err_cap, "Failed reading Central Directory entries.");
    return -11;
  }

  int extracted_count = 0;
  size_t pos = 0;

  for (uint16_t idx = 0; idx < total_entries; ++idx) {
    if (pos + 46 > cd_size || vn_u32_le(cd_buf + pos) != 0x02014b50u) {
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Invalid Central Directory entry at index %u.", idx);
      return -12;
    }

    uint16_t gp_flags = vn_u16_le(cd_buf + pos + 8);
    uint16_t comp_method = vn_u16_le(cd_buf + pos + 10);
    uint32_t expected_crc = vn_u32_le(cd_buf + pos + 16);
    uint32_t comp_size = vn_u32_le(cd_buf + pos + 20);
    uint32_t uncomp_size = vn_u32_le(cd_buf + pos + 24);
    uint16_t name_len = vn_u16_le(cd_buf + pos + 28);
    uint16_t extra_len = vn_u16_le(cd_buf + pos + 30);
    uint16_t comment_len = vn_u16_le(cd_buf + pos + 32);
    uint32_t local_hdr_off = vn_u32_le(cd_buf + pos + 42);

    size_t next_pos = pos + 46 + (size_t)name_len + (size_t)extra_len + (size_t)comment_len;
    if (next_pos > cd_size || name_len == 0 || name_len >= 1024) {
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Malformed entry filename in ZIP archive.");
      return -13;
    }
    if ((gp_flags & 0x0001u) != 0) {
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Encrypted ZIP archives are not supported.");
      return -14;
    }

    char entry_name[1024];
    memcpy(entry_name, cd_buf + pos + 46, name_len);
    entry_name[name_len] = '\0';
    pos = next_pos;

    if (entry_name[name_len - 1] == '/' || entry_name[name_len - 1] == '\\') {
      continue;
    }
    if (vn_has_traversal(entry_name, name_len)) {
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Rejected unsafe path in ZIP archive: %s", entry_name);
      return -15;
    }

    const char *s1 = strrchr(entry_name, '/');
    const char *s2 = strrchr(entry_name, '\\');
    const char *slash = s1 > s2 ? s1 : s2;
    const char *base_name = slash ? (slash + 1) : entry_name;
    if (base_name[0] == '\0' || strcmp(base_name, ".") == 0 || strcmp(base_name, "..") == 0) {
      continue;
    }
    if (vn_is_ignored_meta(entry_name, base_name)) {
      continue;
    }

    /* Safety cap: individual model entries never exceed 256 MiB */
    if (uncomp_size > 268435456u) {
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Entry exceeds 256 MiB safety cap: %s", base_name);
      return -16;
    }

    uint8_t lfh[30];
    if (vn_fseek64(fp, (int64_t)local_hdr_off, SEEK_SET) != 0 ||
        fread(lfh, 1, 30, fp) != 30 ||
        vn_u32_le(lfh) != 0x04034b50u) {
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Invalid Local File Header for %s", base_name);
      return -17;
    }

    uint16_t lfh_name_len = vn_u16_le(lfh + 26);
    uint16_t lfh_extra_len = vn_u16_le(lfh + 28);
    int64_t data_off = (int64_t)local_hdr_off + 30 + (int64_t)lfh_name_len + (int64_t)lfh_extra_len;
    if (data_off + (int64_t)comp_size > file_size || vn_fseek64(fp, data_off, SEEK_SET) != 0) {
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Truncated payload for %s", base_name);
      return -18;
    }

    uint8_t *comp_buf = (uint8_t *)malloc(comp_size > 0 ? comp_size : 1);
    uint8_t *out_buf = (uint8_t *)malloc(uncomp_size > 0 ? uncomp_size : 1);
    if (!comp_buf || !out_buf) {
      free(comp_buf);
      free(out_buf);
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Out of memory extracting %s (%u bytes).", base_name, uncomp_size);
      return -19;
    }

    if (comp_size > 0 && fread(comp_buf, 1, comp_size, fp) != comp_size) {
      free(comp_buf);
      free(out_buf);
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "I/O error reading compressed entry %s", base_name);
      return -20;
    }

    size_t actual_uncomp = (size_t)uncomp_size;
    if (comp_method == 0) {
      if (comp_size != uncomp_size) {
        free(comp_buf);
        free(out_buf);
        free(cd_buf);
        fclose(fp);
        vn_set_err(err_buf, err_cap, "Stored entry size mismatch for %s", base_name);
        return -21;
      }
      if (uncomp_size > 0) memcpy(out_buf, comp_buf, uncomp_size);
    } else if (comp_method == 8) {
      if (uncomp_size == 0) {
        actual_uncomp = 0;
      } else {
        int rc = vn_tinf_uncompress(out_buf, &actual_uncomp, comp_buf, comp_size);
        if (rc != 0 || actual_uncomp != (size_t)uncomp_size) {
          free(comp_buf);
          free(out_buf);
          free(cd_buf);
          fclose(fp);
          vn_set_err(err_buf, err_cap, "DEFLATE decompression failed (%d) for %s", rc, base_name);
          return -22;
        }
      }
    } else {
      free(comp_buf);
      free(out_buf);
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Unsupported compression method %u for %s", comp_method, base_name);
      return -23;
    }
    free(comp_buf);

    uint32_t actual_crc = vn_crc32_compute(0, out_buf, actual_uncomp);
    if (actual_crc != expected_crc) {
      free(out_buf);
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "CRC-32 mismatch for %s (0x%08x != 0x%08x)",
                 base_name, actual_crc, expected_crc);
      return -24;
    }

    char out_path[2048];
#ifdef _WIN32
    int nw = snprintf(out_path, sizeof(out_path), "%s\\%s", dest_dir_utf8, base_name);
#else
    int nw = snprintf(out_path, sizeof(out_path), "%s/%s", dest_dir_utf8, base_name);
#endif
    if (nw <= 0 || (size_t)nw >= sizeof(out_path)) {
      free(out_buf);
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Output path too long for %s", base_name);
      return -25;
    }

    FILE *out_fp = vn_fopen_utf8(out_path, "wb");
    if (!out_fp) {
      free(out_buf);
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Cannot write extracted file: %s", out_path);
      return -26;
    }
    if (actual_uncomp > 0 && fwrite(out_buf, 1, actual_uncomp, out_fp) != actual_uncomp) {
      fclose(out_fp);
      free(out_buf);
      free(cd_buf);
      fclose(fp);
      vn_set_err(err_buf, err_cap, "Disk write error for %s", out_path);
      return -27;
    }
    fclose(out_fp);
    free(out_buf);
    extracted_count++;
  }

  free(cd_buf);
  fclose(fp);

  if (extracted_count == 0) {
    vn_set_err(err_buf, err_cap, "No regular model files found inside ZIP archive.");
    return -28;
  }
  return extracted_count;
}

float vn_infer_blank_penalty_utf8(const char *tokens_path_utf8) {
  if (!tokens_path_utf8) return 0.0f;
  FILE *fp = vn_fopen_utf8(tokens_path_utf8, "rb");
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
