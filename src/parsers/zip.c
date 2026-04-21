#include "parsers/zip.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "file_io.h"

static uint16_t le16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool zip_matches(const uint8_t *buf, size_t len) {
    if (len < 4) return false;
    return (buf[0] == 0x50 && buf[1] == 0x4B)
        && (buf[2] == 0x03 || buf[2] == 0x05 || buf[2] == 0x07);
}

static const char *compression_method(uint16_t m) {
    switch (m) {
        case 0:  return "Stored";
        case 1:  return "Shrunk";
        case 6:  return "Imploded";
        case 8:  return "Deflated";
        case 9:  return "Enhanced Deflate";
        case 12: return "bzip2";
        case 14: return "LZMA";
        case 98: return "PPMd";
        case 99: return "AES encrypted";
    }
    return "other";
}

/* Detect if this ZIP is a well-known container format */
static const char *detect_container(const uint8_t *buf, size_t size) {
    /* APK / AAB */
    if (size > 100) {
        /* Check for AndroidManifest.xml or META-INF/MANIFEST.MF */
        const char *p = (const char *)buf;
        for (size_t i = 0; i + 8 < size; i++) {
            if (memcmp(p + i, "META-INF", 8) == 0) return "JAR/APK";
            if (memcmp(p + i, "AndroidM", 8) == 0) return "APK (Android)";
            if (i > 4096) break;
        }
    }
    return NULL;
}

int zip_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (!zip_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "ZIP");
    metadata_addf(out, "File Size", "%zu bytes", size);

    /* Locate End of Central Directory (EOCD): scan backwards for signature 0x06054b50.
     * EOCD is 22 bytes + comment (max 65535), so scan last 65557 bytes. */
    size_t scan_start = size >= 65557 ? size - 65557 : 0;
    const uint8_t *eocd = NULL;
    for (size_t i = size >= 4 ? size - 4 : 0; i >= scan_start; i--) {
        if (buf[i] == 0x50 && buf[i+1] == 0x4B &&
            buf[i+2] == 0x05 && buf[i+3] == 0x06) {
            eocd = buf + i;
            break;
        }
        if (i == 0) break;
    }

    if (!eocd || (size_t)(eocd - buf) + 22 > size) {
        metadata_add(out, "Note", "EOCD record not found (truncated or spanned archive)");
        file_io_munmap(buf, size);
        return 0;
    }

    uint16_t disk_num    = le16(eocd + 4);
    uint16_t start_disk  = le16(eocd + 6);
    uint16_t disk_entries= le16(eocd + 8);
    uint16_t total_entries = le16(eocd + 10);
    uint32_t cd_size     = le32(eocd + 12);
    uint32_t cd_offset   = le32(eocd + 16);
    uint16_t comment_len = le16(eocd + 20);

    metadata_addf(out, "Total Entries",  "%u", total_entries);
    metadata_addf(out, "CD Offset",      "0x%08x", cd_offset);
    metadata_addf(out, "CD Size",        "%u bytes", cd_size);

    bool is_zip64 = (total_entries == 0xFFFF || cd_offset == 0xFFFFFFFF);
    if (is_zip64) {
        metadata_add(out, "ZIP64", "yes");
        /* TODO: parse ZIP64 EOCD locator and record for true values */
    }

    if (disk_num != 0 || start_disk != 0 || disk_entries != total_entries)
        metadata_add(out, "Spanned Archive", "yes");

    if (comment_len > 0 && (size_t)(eocd - buf) + 22 + comment_len <= size) {
        char *cmt = strndup((const char *)(eocd + 22), comment_len);
        metadata_add(out, "Archive Comment", cmt ? cmt : "");
        free(cmt);
    }

    /* Walk Central Directory */
    if (cd_offset == 0xFFFFFFFF || cd_offset + cd_size > size) {
        file_io_munmap(buf, size);
        return 0;
    }

    uint64_t compressed_total   = 0;
    uint64_t uncompressed_total = 0;
    uint32_t encrypted_count    = 0;
    char     methods[128] = {0}; size_t mpos = 0;
    uint16_t last_method = 0xFFFF;

    size_t off    = cd_offset;
    size_t cd_end = cd_offset + cd_size;
    if (cd_end > size) cd_end = size;

    for (uint32_t i = 0; i < total_entries && off + 46 <= cd_end; i++) {
        if (buf[off] != 0x50 || buf[off+1] != 0x4B ||
            buf[off+2] != 0x01 || buf[off+3] != 0x02) break;

        uint16_t gp_flags     = le16(buf + off + 8);
        uint16_t method       = le16(buf + off + 10);
        uint16_t mod_time     = le16(buf + off + 12);
        uint16_t mod_date     = le16(buf + off + 14);
        uint32_t comp_size    = le32(buf + off + 20);
        uint32_t uncomp_size  = le32(buf + off + 24);
        uint16_t name_len     = le16(buf + off + 28);
        uint16_t extra_len    = le16(buf + off + 30);
        uint16_t comment_len2 = le16(buf + off + 32);

        compressed_total   += comp_size;
        uncompressed_total += uncomp_size;
        if (gp_flags & 0x01) encrypted_count++;

        if (method != last_method && mpos + 20 < sizeof(methods)) {
            const char *mname = compression_method(method);
            int w = snprintf(methods + mpos, sizeof(methods) - mpos,
                             "%s%s", mpos ? ", " : "", mname);
            if (w > 0) mpos += (size_t)w;
            last_method = method;
        }

        (void)mod_time; (void)mod_date;

        off += 46 + name_len + extra_len + comment_len2;
    }

    if (uncompressed_total > 0) {
        metadata_addf(out, "Compressed Size",   "%llu bytes",
                      (unsigned long long)compressed_total);
        metadata_addf(out, "Uncompressed Size", "%llu bytes",
                      (unsigned long long)uncompressed_total);
        if (uncompressed_total > 0) {
            double ratio = 100.0 * (1.0 - (double)compressed_total / uncompressed_total);
            metadata_addf(out, "Compression Ratio", "%.1f%%", ratio);
        }
    }
    if (mpos) metadata_add(out, "Compression Methods", methods);
    if (encrypted_count > 0)
        metadata_addf(out, "Encrypted Entries", "%u", encrypted_count);

    /* Container detection */
    const char *container = detect_container(buf, size < 8192 ? size : 8192);
    if (container) metadata_add(out, "Container Type", container);

    file_io_munmap(buf, size);
    return 0;
}
