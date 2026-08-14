#include "parsers/archives.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "byteorder.h"
#include "file_io.h"

#define MAP_OR_FAIL(path, buf, size) \
    size_t size = 0; \
    uint8_t *buf = file_io_mmap(path, &size); \
    if (!buf) return -1

static void add_epoch(MetadataList *out, const char *key, time_t t) {
    if (t <= 0) return;
    struct tm tm_buf;
    char stamp[64];
    if (!gmtime_r(&t, &tm_buf)) return;
    if (strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S UTC", &tm_buf) == 0) return;
    metadata_add(out, key, stamp);
}

static uint64_t oct_value(const uint8_t *p, size_t n) {
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '7') break;
        v = (v << 3) | (uint64_t)(p[i] - '0');
    }
    return v;
}

static void add_field(MetadataList *out, const char *key,
                      const uint8_t *p, size_t n) {
    char tmp[256];
    if (n >= sizeof(tmp)) n = sizeof(tmp) - 1;
    size_t w = 0;
    for (size_t i = 0; i < n; i++) {
        if (p[i] == 0) break;
        if (p[i] >= 0x20 && p[i] < 0x7F) tmp[w++] = (char)p[i];
    }
    tmp[w] = 0;
    if (w > 0) metadata_add(out, key, tmp);
}

bool gzip_matches(const uint8_t *buf, size_t len) {
    return len >= 3 && buf[0] == 0x1F && buf[1] == 0x8B && buf[2] == 0x08;
}

int gzip_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "gzip");
    metadata_add(out, "Compression Method", "deflate");

    if (size >= 10) {
        uint8_t flg = buf[3];
        add_epoch(out, "Compressed At", (time_t)le32(buf + 4));

        uint8_t xfl = buf[8];
        if (xfl == 2)      metadata_add(out, "Compression Level", "best");
        else if (xfl == 4) metadata_add(out, "Compression Level", "fastest");

        static const char *OS[] = {
            "FAT", "Amiga", "VMS", "Unix", "VM/CMS", "Atari TOS", "HPFS",
            "Macintosh", "Z-System", "CP/M", "TOPS-20", "NTFS", "QDOS", "Acorn",
        };
        if (buf[9] < sizeof(OS) / sizeof(OS[0])) {
            metadata_add(out, "Source OS", OS[buf[9]]);
        }

        size_t off = 10;
        if ((flg & 0x04) && off + 2 <= size) {
            off += 2 + le16(buf + off);
        }
        if ((flg & 0x08) && off < size) {
            add_field(out, "Original Filename", buf + off, size - off);
            while (off < size && buf[off]) off++;
            off++;
        }
        if ((flg & 0x10) && off < size) {
            add_field(out, "Comment", buf + off, size - off);
        }
        if (flg & 0x02) metadata_add(out, "Header CRC", "present");
    }

    if (size >= 8) {
        metadata_addf(out, "CRC32", "0x%08x", le32(buf + size - 8));
        uint32_t isize = le32(buf + size - 4);
        metadata_addf(out, "Uncompressed Size", "%u bytes", isize);
        if (isize > 0) {
            metadata_addf(out, "Compression Ratio", "%.1f%%",
                          100.0 * (double)size / (double)isize);
        }
    }

    file_io_munmap(buf, size);
    return 0;
}

bool bzip2_matches(const uint8_t *buf, size_t len) {
    return len >= 4 && buf[0] == 'B' && buf[1] == 'Z' && buf[2] == 'h'
        && buf[3] >= '1' && buf[3] <= '9';
}

int bzip2_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add (out, "Format",     "bzip2");
    metadata_addf(out, "Block Size", "%d KB", (buf[3] - '0') * 100);

    if (size >= 10 && memcmp(buf + 4, "\x31\x41\x59\x26\x53\x59", 6) == 0) {
        metadata_add(out, "Stream", "compressed data");
    } else if (size >= 10 && memcmp(buf + 4, "\x17\x72\x45\x38\x50\x90", 6) == 0) {
        metadata_add(out, "Stream", "empty");
    }

    file_io_munmap(buf, size);
    return 0;
}

bool xz_matches(const uint8_t *buf, size_t len) {
    static const uint8_t SIG[6] = { 0xFD, '7', 'z', 'X', 'Z', 0x00 };
    return len >= 6 && memcmp(buf, SIG, 6) == 0;
}

int xz_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "xz");

    if (size >= 8) {
        static const char *CHECK[] = {
            "none", "CRC32", NULL, NULL, "CRC64",
            NULL, NULL, NULL, NULL, NULL, "SHA-256",
        };
        uint8_t id = buf[7] & 0x0F;
        const char *name = id < sizeof(CHECK) / sizeof(CHECK[0]) ? CHECK[id] : NULL;
        metadata_add(out, "Integrity Check", name ? name : "reserved");
    }

    if (size >= 12 && memcmp(buf + size - 2, "YZ", 2) == 0) {
        metadata_add(out, "Stream Footer", "valid");
    }

    file_io_munmap(buf, size);
    return 0;
}

bool zstd_matches(const uint8_t *buf, size_t len) {
    return len >= 4 && le32(buf) == 0xFD2FB528u;
}

int zstd_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "Zstandard");

    if (size >= 5) {
        uint8_t d = buf[4];
        uint8_t fcs_id  = (uint8_t)(d >> 6);
        bool    single  = (d & 0x20) != 0;
        bool    checksum = (d & 0x04) != 0;
        uint8_t did_id  = (uint8_t)(d & 0x03);

        metadata_add(out, "Single Segment",   single   ? "yes" : "no");
        metadata_add(out, "Content Checksum", checksum ? "yes" : "no");

        size_t off = 5;
        if (!single) off += 1;

        static const uint8_t DID[] = { 0, 1, 2, 4 };
        off += DID[did_id];

        static const uint8_t FCS[] = { 0, 2, 4, 8 };
        uint8_t fcs = FCS[fcs_id];
        if (fcs_id == 0 && single) fcs = 1;

        if (fcs > 0 && off + fcs <= size) {
            uint64_t content = 0;
            for (uint8_t i = 0; i < fcs; i++) {
                content |= (uint64_t)buf[off + i] << (8 * i);
            }
            if (fcs == 2) content += 256;
            metadata_addf(out, "Uncompressed Size", "%llu bytes",
                          (unsigned long long)content);
        }
    }

    file_io_munmap(buf, size);
    return 0;
}

bool lz4_matches(const uint8_t *buf, size_t len) {
    return len >= 4 && le32(buf) == 0x184D2204u;
}

int lz4_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "LZ4");

    if (size >= 6) {
        uint8_t flg = buf[4];
        uint8_t bd  = buf[5];
        metadata_addf(out, "Frame Version",     "%u", (unsigned)(flg >> 6));
        metadata_add (out, "Block Independence", (flg & 0x20) ? "yes" : "no");
        metadata_add (out, "Block Checksum",     (flg & 0x10) ? "yes" : "no");
        metadata_add (out, "Content Checksum",   (flg & 0x04) ? "yes" : "no");

        static const char *BSIZE[] = {
            NULL, NULL, NULL, NULL, "64 KB", "256 KB", "1 MB", "4 MB",
        };
        uint8_t idx = (uint8_t)((bd >> 4) & 0x07);
        if (BSIZE[idx]) metadata_add(out, "Max Block Size", BSIZE[idx]);

        if ((flg & 0x08) && size >= 14) {
            metadata_addf(out, "Uncompressed Size", "%llu bytes",
                          (unsigned long long)le64(buf + 6));
        }
    }

    file_io_munmap(buf, size);
    return 0;
}

bool sevenzip_matches(const uint8_t *buf, size_t len) {
    static const uint8_t SIG[6] = { '7', 'z', 0xBC, 0xAF, 0x27, 0x1C };
    return len >= 6 && memcmp(buf, SIG, 6) == 0;
}

int sevenzip_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "7-Zip");

    if (size >= 32) {
        metadata_addf(out, "Version", "%u.%u", buf[6], buf[7]);
        metadata_addf(out, "Next Header Offset", "%llu",
                      (unsigned long long)le64(buf + 12));
        metadata_addf(out, "Next Header Size", "%llu bytes",
                      (unsigned long long)le64(buf + 20));
        metadata_addf(out, "Next Header CRC", "0x%08x", le32(buf + 28));
    }

    file_io_munmap(buf, size);
    return 0;
}

bool rar_matches(const uint8_t *buf, size_t len) {
    return len >= 7 && memcmp(buf, "Rar!\x1A\x07", 6) == 0;
}

int rar_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "RAR");
    if (size >= 8 && buf[6] == 0x01 && buf[7] == 0x00) {
        metadata_add(out, "RAR Version", "5.0+");
    } else if (buf[6] == 0x00) {
        metadata_add(out, "RAR Version", "1.5 - 4.x");
    }

    file_io_munmap(buf, size);
    return 0;
}

bool tar_matches(const uint8_t *buf, size_t len) {
    if (len < 265) return false;
    if (memcmp(buf + 257, "ustar\0" "00", 8) == 0) return true;
    if (memcmp(buf + 257, "ustar  \0", 8) == 0)    return true;
    return false;
}

int tar_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "tar");
    if (size >= 265) {
        metadata_add(out, "Variant",
                     memcmp(buf + 257, "ustar  \0", 8) == 0 ? "GNU tar" : "POSIX ustar");
    }

    if (size >= 512) {
        add_field(out, "First Entry", buf, 100);
        metadata_addf(out, "First Entry Size", "%llu bytes",
                      (unsigned long long)oct_value(buf + 124, 12));
        metadata_addf(out, "First Entry Mode", "%04llo",
                      (unsigned long long)oct_value(buf + 100, 8));
        add_epoch(out, "First Entry Modified", (time_t)oct_value(buf + 136, 12));
        add_field(out, "Owner Name", buf + 265, 32);
        add_field(out, "Group Name", buf + 297, 32);

        size_t entries = 0;
        size_t off = 0;
        while (off + 512 <= size && entries < 100000) {
            if (buf[off] == 0) break;
            uint64_t esize = oct_value(buf + off + 124, 12);
            entries++;
            off += 512 + ((esize + 511) / 512) * 512;
        }
        metadata_addf(out, "Entry Count", "%zu", entries);
    }

    file_io_munmap(buf, size);
    return 0;
}

bool cab_matches(const uint8_t *buf, size_t len) {
    return len >= 8 && memcmp(buf, "MSCF\0\0\0\0", 8) == 0;
}

int cab_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "Microsoft Cabinet");
    if (size >= 36) {
        metadata_addf(out, "Cabinet Size", "%u bytes", le32(buf + 8));
        metadata_addf(out, "Version",      "%u.%u", buf[25], buf[24]);
        metadata_addf(out, "Folder Count", "%u", le16(buf + 26));
        metadata_addf(out, "File Count",   "%u", le16(buf + 28));
        uint16_t flags = le16(buf + 30);
        if (flags & 0x0001) metadata_add(out, "Continued From", "previous cabinet");
        if (flags & 0x0002) metadata_add(out, "Continued To",   "next cabinet");
        if (flags & 0x0004) metadata_add(out, "Reserve Fields", "present");
        metadata_addf(out, "Set ID",       "%u", le16(buf + 32));
    }

    file_io_munmap(buf, size);
    return 0;
}

bool cpio_matches(const uint8_t *buf, size_t len) {
    if (len < 6) return false;
    return memcmp(buf, "070701", 6) == 0
        || memcmp(buf, "070702", 6) == 0
        || memcmp(buf, "070707", 6) == 0;
}

static uint64_t hex_value(const uint8_t *p, size_t n) {
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = p[i];
        int d;
        if      (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = (v << 4) | (uint64_t)d;
    }
    return v;
}

int cpio_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "cpio");
    if (memcmp(buf, "070701", 6) == 0) {
        metadata_add(out, "Variant", "SVR4 (newc)");
    } else if (memcmp(buf, "070702", 6) == 0) {
        metadata_add(out, "Variant", "SVR4 with CRC");
    } else {
        metadata_add(out, "Variant", "POSIX octal (odc)");
    }

    if (size >= 110 && buf[5] != '7') {
        metadata_addf(out, "First Entry Mode", "%04llo",
                      (unsigned long long)hex_value(buf + 14, 8));
        metadata_addf(out, "First Entry Size", "%llu bytes",
                      (unsigned long long)hex_value(buf + 54, 8));
        add_epoch(out, "First Entry Modified", (time_t)hex_value(buf + 46, 8));
        uint64_t namesize = hex_value(buf + 94, 8);
        if (namesize > 0 && 110 + namesize <= size) {
            add_field(out, "First Entry", buf + 110, (size_t)namesize);
        }
    }

    file_io_munmap(buf, size);
    return 0;
}

bool ar_matches(const uint8_t *buf, size_t len) {
    return len >= 8 && memcmp(buf, "!<arch>\n", 8) == 0;
}

int ar_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    bool is_deb = size >= 24 && memcmp(buf + 8, "debian-binary", 13) == 0;
    metadata_add(out, "Format", is_deb ? "Debian package" : "ar archive");

    size_t off = 8;
    size_t members = 0;
    while (off + 60 <= size && members < 10000) {
        if (buf[off + 58] != 0x60 || buf[off + 59] != 0x0A) break;

        uint64_t msize = 0;
        for (int i = 0; i < 10; i++) {
            uint8_t c = buf[off + 48 + i];
            if (c < '0' || c > '9') break;
            msize = msize * 10 + (uint64_t)(c - '0');
        }

        if (members == 0) {
            add_field(out, "First Member", buf + off, 16);
            add_epoch(out, "First Member Modified",
                      (time_t)oct_value(buf + off + 16, 12));
        }
        if (!is_deb && members == 0) {
            if (memcmp(buf + off, "/ ", 2) == 0 || memcmp(buf + off, "__.SYMDEF", 9) == 0) {
                metadata_add(out, "Archive Kind", "static library");
            }
        }

        members++;
        off += 60 + msize + (msize & 1);
    }
    metadata_addf(out, "Member Count", "%zu", members);

    file_io_munmap(buf, size);
    return 0;
}
