#include "parsers/fsimg.h"

#include <stdio.h>
#include <string.h>

#include "byteorder.h"
#include "file_io.h"

#define MBR_SIG_OFFSET   510
#define MBR_PART_OFFSET  446
#define MBR_PART_COUNT   4
#define SPARSE_MAGIC     0xED26FF3Au

static void add_size(MetadataList *out, const char *key, uint64_t bytes) {
    static const char *UNIT[] = { "bytes", "KB", "MB", "GB", "TB" };
    double v = (double)bytes;
    int u = 0;
    while (v >= 1024.0 && u < 4) {
        v /= 1024.0;
        u++;
    }
    if (u == 0) metadata_addf(out, key, "%llu bytes", (unsigned long long)bytes);
    else        metadata_addf(out, key, "%.1f %s", v, UNIT[u]);
}

static void add_trimmed(MetadataList *out, const char *key,
                        const uint8_t *p, size_t n) {
    char tmp[64];
    if (n >= sizeof(tmp)) n = sizeof(tmp) - 1;
    size_t w = 0;
    for (size_t i = 0; i < n; i++) {
        if (p[i] >= 0x20 && p[i] < 0x7F) tmp[w++] = (char)p[i];
    }
    while (w > 0 && tmp[w - 1] == ' ') w--;
    tmp[w] = 0;
    if (w > 0) metadata_add(out, key, tmp);
}

static bool sane_bpb(const uint8_t *b) {
    uint16_t bps = le16(b + 11);
    if (bps != 512 && bps != 1024 && bps != 2048 && bps != 4096) return false;

    uint8_t spc = b[13];
    if (spc == 0 || (spc & (spc - 1)) != 0 || spc > 128) return false;

    if (le16(b + 14) == 0) return false;
    if (b[16] != 1 && b[16] != 2) return false;
    return true;
}

bool fat_matches(const uint8_t *buf, size_t len) {
    if (len < 512) return false;
    if (buf[MBR_SIG_OFFSET] != 0x55 || buf[MBR_SIG_OFFSET + 1] != 0xAA) return false;
    if (!((buf[0] == 0xEB && buf[2] == 0x90) || buf[0] == 0xE9)) return false;
    return sane_bpb(buf);
}

int fat_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    uint16_t bps      = le16(buf + 11);
    uint8_t  spc      = buf[13];
    uint16_t reserved = le16(buf + 14);
    uint8_t  nfats    = buf[16];
    uint16_t root_ent = le16(buf + 17);
    uint32_t tot_sec  = le16(buf + 19);
    uint16_t fat_sz16 = le16(buf + 22);
    uint32_t fat_sz32 = le32(buf + 36);

    if (tot_sec == 0) tot_sec = le32(buf + 32);
    uint32_t fat_sz = fat_sz16 ? fat_sz16 : fat_sz32;

    uint32_t root_sectors = ((uint32_t)root_ent * 32 + bps - 1) / bps;
    uint32_t meta_sectors = reserved + (uint32_t)nfats * fat_sz + root_sectors;
    uint32_t clusters = 0;
    if (tot_sec > meta_sectors && spc > 0) {
        clusters = (tot_sec - meta_sectors) / spc;
    }

    const char *kind = clusters < 4085  ? "FAT12"
                     : clusters < 65525 ? "FAT16" : "FAT32";
    bool is32 = (fat_sz16 == 0);

    metadata_add (out, "Format",             "FAT filesystem");
    metadata_add (out, "FAT Type",           kind);
    add_trimmed  (out, "OEM Name",           buf + 3, 8);
    metadata_addf(out, "Bytes Per Sector",   "%u", bps);
    metadata_addf(out, "Sectors Per Cluster", "%u", spc);
    metadata_addf(out, "Cluster Size",       "%u bytes", (unsigned)(bps * spc));
    metadata_addf(out, "Reserved Sectors",   "%u", reserved);
    metadata_addf(out, "FAT Count",          "%u", nfats);
    metadata_addf(out, "Sectors Per FAT",    "%u", fat_sz);
    metadata_addf(out, "Total Sectors",      "%u", tot_sec);
    metadata_addf(out, "Cluster Count",      "%u", clusters);
    add_size(out, "Volume Size", (uint64_t)tot_sec * bps);

    if (root_ent > 0) metadata_addf(out, "Root Entries", "%u", root_ent);
    metadata_addf(out, "Media Descriptor", "0x%02x", buf[21]);

    uint32_t hidden = le32(buf + 28);
    if (hidden > 0) metadata_addf(out, "Hidden Sectors", "%u", hidden);

    size_t ext = is32 ? 64 : 36;
    if (buf[ext + 2] == 0x29) {
        metadata_addf(out, "Volume Serial", "%04X-%04X",
                      le16(buf + ext + 5), le16(buf + ext + 3));
        add_trimmed(out, "Volume Label",  buf + ext + 7, 11);
        add_trimmed(out, "FS Type Label", buf + ext + 18, 8);
    }

    if (is32) {
        metadata_addf(out, "Root Cluster",   "%u", le32(buf + 44));
        metadata_addf(out, "FSInfo Sector",  "%u", le16(buf + 48));
        metadata_addf(out, "Backup Boot Sector", "%u", le16(buf + 50));
        uint16_t fsver = le16(buf + 42);
        metadata_addf(out, "FAT32 Version",  "%u.%u",
                      (unsigned)(fsver >> 8), (unsigned)(fsver & 0xFF));
    }

    file_io_munmap(buf, size);
    return 0;
}

static const char *part_type(uint8_t t) {
    switch (t) {
        case 0x01: return "FAT12";
        case 0x04: return "FAT16 <32M";
        case 0x05: return "Extended (CHS)";
        case 0x06: return "FAT16";
        case 0x07: return "NTFS / exFAT / HPFS";
        case 0x0B: return "FAT32 (CHS)";
        case 0x0C: return "FAT32 (LBA)";
        case 0x0E: return "FAT16 (LBA)";
        case 0x0F: return "Extended (LBA)";
        case 0x11: return "Hidden FAT12";
        case 0x27: return "Windows Recovery";
        case 0x42: return "Windows dynamic";
        case 0x82: return "Linux swap";
        case 0x83: return "Linux";
        case 0x85: return "Linux extended";
        case 0x8E: return "Linux LVM";
        case 0xA5: return "FreeBSD";
        case 0xA6: return "OpenBSD";
        case 0xA8: return "macOS UFS";
        case 0xAB: return "macOS boot";
        case 0xAF: return "macOS HFS+";
        case 0xEE: return "GPT protective";
        case 0xEF: return "EFI system";
        case 0xFD: return "Linux RAID";
    }
    return NULL;
}

bool mbr_matches(const uint8_t *buf, size_t len) {
    if (len < 512) return false;
    if (buf[MBR_SIG_OFFSET] != 0x55 || buf[MBR_SIG_OFFSET + 1] != 0xAA) return false;

    int usable = 0;
    for (int i = 0; i < MBR_PART_COUNT; i++) {
        const uint8_t *e = buf + MBR_PART_OFFSET + i * 16;
        if (e[0] != 0x00 && e[0] != 0x80) return false;

        uint8_t  type    = e[4];
        uint32_t start   = le32(e + 8);
        uint32_t sectors = le32(e + 12);

        if (type == 0) {
            if (start != 0 || sectors != 0) return false;
            continue;
        }
        if (sectors == 0) return false;
        usable++;
    }
    return usable > 0;
}

int mbr_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    metadata_add(out, "Format", "MBR partitioned disk image");

    uint32_t disk_id = le32(buf + 440);
    if (disk_id != 0) metadata_addf(out, "Disk Signature", "0x%08x", disk_id);

    int count = 0;
    uint64_t used = 0;
    for (int i = 0; i < MBR_PART_COUNT; i++) {
        const uint8_t *e = buf + MBR_PART_OFFSET + i * 16;
        uint8_t type = e[4];
        if (type == 0) continue;

        uint32_t start   = le32(e + 8);
        uint32_t sectors = le32(e + 12);
        const char *name = part_type(type);

        char key[32];
        snprintf(key, sizeof(key), "Partition %d", i + 1);

        char detail[160];
        int w = snprintf(detail, sizeof(detail), "%s (0x%02x), LBA %u, ",
                         name ? name : "unknown", type, start);
        uint64_t bytes = (uint64_t)sectors * 512;
        double v = (double)bytes;
        const char *unit = "bytes";
        if (v >= 1024.0 * 1024 * 1024) { v /= 1024.0 * 1024 * 1024; unit = "GB"; }
        else if (v >= 1024.0 * 1024)   { v /= 1024.0 * 1024;        unit = "MB"; }
        else if (v >= 1024.0)          { v /= 1024.0;               unit = "KB"; }

        if (strcmp(unit, "bytes") == 0) {
            snprintf(detail + w, sizeof(detail) - (size_t)w, "%llu bytes%s",
                     (unsigned long long)bytes, e[0] == 0x80 ? ", bootable" : "");
        } else {
            snprintf(detail + w, sizeof(detail) - (size_t)w, "%.1f %s%s",
                     v, unit, e[0] == 0x80 ? ", bootable" : "");
        }

        metadata_add(out, key, detail);
        used += bytes;
        count++;
    }

    metadata_addf(out, "Partition Count", "%d", count);
    add_size(out, "Partitioned Space", used);

    file_io_munmap(buf, size);
    return 0;
}

bool sparse_matches(const uint8_t *buf, size_t len) {
    return len >= 28 && le32(buf) == SPARSE_MAGIC;
}

int sparse_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    uint16_t file_hdr = le16(buf + 8);
    uint16_t chunk_hdr = le16(buf + 10);
    uint32_t blk_sz   = le32(buf + 12);
    uint32_t total_bl = le32(buf + 16);
    uint32_t total_ch = le32(buf + 20);

    metadata_add (out, "Format",       "Android sparse image");
    metadata_addf(out, "Version",      "%u.%u", le16(buf + 4), le16(buf + 6));
    metadata_addf(out, "Block Size",   "%u bytes", blk_sz);
    metadata_addf(out, "Total Blocks", "%u", total_bl);
    metadata_addf(out, "Total Chunks", "%u", total_ch);
    add_size(out, "Expanded Size", (uint64_t)total_bl * blk_sz);
    metadata_addf(out, "Image Checksum", "0x%08x", le32(buf + 24));

    size_t off = file_hdr;
    unsigned raw = 0, fill = 0, skip = 0, crc = 0;
    for (uint32_t i = 0; i < total_ch && off + chunk_hdr <= size; i++) {
        uint16_t type  = le16(buf + off);
        uint32_t total = le32(buf + off + 8);
        if (total < chunk_hdr) break;

        switch (type) {
            case 0xCAC1: raw++;  break;
            case 0xCAC2: fill++; break;
            case 0xCAC3: skip++; break;
            case 0xCAC4: crc++;  break;
            default: i = total_ch; break;
        }
        off += total;
    }
    if (raw)  metadata_addf(out, "Raw Chunks",       "%u", raw);
    if (fill) metadata_addf(out, "Fill Chunks",      "%u", fill);
    if (skip) metadata_addf(out, "Don't Care Chunks", "%u", skip);
    if (crc)  metadata_addf(out, "CRC32 Chunks",     "%u", crc);

    file_io_munmap(buf, size);
    return 0;
}
