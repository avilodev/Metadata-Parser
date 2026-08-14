#include "parsers/diskimg.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "byteorder.h"
#include "file_io.h"

#define MAP_OR_FAIL(path, buf, size) \
    size_t size = 0; \
    uint8_t *buf = file_io_mmap(path, &size); \
    if (!buf) return -1

#define EXT_SB_OFFSET 1024

static void add_bytes(MetadataList *out, const char *key, uint64_t bytes) {
    static const char *UNIT[] = { "bytes", "KB", "MB", "GB", "TB", "PB" };
    double v = (double)bytes;
    int u = 0;
    while (v >= 1024.0 && u < 5) {
        v /= 1024.0;
        u++;
    }
    if (u == 0) metadata_addf(out, key, "%llu bytes", (unsigned long long)bytes);
    else        metadata_addf(out, key, "%.1f %s", v, UNIT[u]);
}

bool qcow2_matches(const uint8_t *buf, size_t len) {
    return len >= 8 && memcmp(buf, "QFI\xFB", 4) == 0;
}

int qcow2_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add (out, "Format",  "QEMU QCOW2");
    metadata_addf(out, "Version", "%u", be32(buf + 4));

    if (size >= 72) {
        uint64_t backing_off = be64(buf + 8);
        uint32_t backing_len = be32(buf + 16);
        if (backing_off > 0 && backing_len > 0 && backing_len < 4096 &&
            backing_off + backing_len <= size) {
            char name[512];
            size_t n = backing_len < sizeof(name) - 1 ? backing_len : sizeof(name) - 1;
            memcpy(name, buf + backing_off, n);
            name[n] = 0;
            metadata_add(out, "Backing File", name);
        }

        metadata_addf(out, "Cluster Bits", "%u", be32(buf + 20));
        add_bytes(out, "Virtual Size", be64(buf + 24));

        uint32_t crypt = be32(buf + 32);
        metadata_add(out, "Encryption",
                     crypt == 0 ? "none" : crypt == 1 ? "AES" : "LUKS");
        metadata_addf(out, "Snapshot Count", "%u", be32(buf + 60));
    }

    file_io_munmap(buf, size);
    return 0;
}

bool vmdk_matches(const uint8_t *buf, size_t len) {
    if (len >= 4 && memcmp(buf, "KDMV", 4) == 0) return true;
    if (len >= 21 && memcmp(buf, "# Disk DescriptorFile", 21) == 0) return true;
    return false;
}

int vmdk_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "VMware VMDK");

    if (memcmp(buf, "KDMV", 4) == 0) {
        metadata_add (out, "Variant", "sparse extent");
        if (size >= 64) {
            metadata_addf(out, "Version",   "%u", le32(buf + 4));
            metadata_addf(out, "Flags",     "0x%08x", le32(buf + 8));
            add_bytes(out, "Capacity", le64(buf + 12) * 512);
            add_bytes(out, "Grain Size", le64(buf + 20) * 512);
        }
    } else {
        metadata_add(out, "Variant", "descriptor file");
    }

    file_io_munmap(buf, size);
    return 0;
}

bool vhd_matches(const uint8_t *buf, size_t len) {
    return len >= 8 && memcmp(buf, "conectix", 8) == 0;
}

int vhd_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    static const char *DISK_TYPE[] = {
        NULL, "reserved", "fixed", "dynamic", "differencing",
    };

    metadata_add(out, "Format", "Microsoft VHD");
    if (size >= 512) {
        metadata_addf(out, "Format Version", "%u.%u", be16(buf + 12), be16(buf + 14));

        time_t t = (time_t)be32(buf + 24) + 946684800;
        struct tm tm_buf;
        char stamp[64];
        if (gmtime_r(&t, &tm_buf) &&
            strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S UTC", &tm_buf)) {
            metadata_add(out, "Created", stamp);
        }

        char app[5] = {0};
        memcpy(app, buf + 28, 4);
        metadata_add (out, "Creator Application", app);
        metadata_addf(out, "Creator Version", "%u.%u", be16(buf + 32), be16(buf + 34));

        char host[5] = {0};
        memcpy(host, buf + 36, 4);
        metadata_add(out, "Creator Host OS",
                     memcmp(host, "Wi2k", 4) == 0 ? "Windows" :
                     memcmp(host, "Mac ", 4) == 0 ? "Macintosh" : host);

        add_bytes(out, "Original Size", be64(buf + 40));
        add_bytes(out, "Current Size",  be64(buf + 48));

        uint32_t dt = be32(buf + 60);
        if (dt < sizeof(DISK_TYPE) / sizeof(DISK_TYPE[0]) && DISK_TYPE[dt]) {
            metadata_add(out, "Disk Type", DISK_TYPE[dt]);
        }
    }

    file_io_munmap(buf, size);
    return 0;
}

bool vhdx_matches(const uint8_t *buf, size_t len) {
    return len >= 8 && memcmp(buf, "vhdxfile", 8) == 0;
}

int vhdx_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "Microsoft VHDX");
    if (size >= 520) {
        char creator[257];
        size_t w = 0;
        for (int i = 0; i < 512 && w + 1 < sizeof(creator); i += 2) {
            uint8_t lo = buf[8 + i];
            uint8_t hi = buf[9 + i];
            if (lo == 0 && hi == 0) break;
            if (hi == 0 && lo >= 0x20 && lo < 0x7F) creator[w++] = (char)lo;
        }
        creator[w] = 0;
        if (w > 0) metadata_add(out, "Creator", creator);
    }

    file_io_munmap(buf, size);
    return 0;
}

bool vdi_matches(const uint8_t *buf, size_t len) {
    return len >= 68 && le32(buf + 64) == 0xBEDA107Fu;
}

int vdi_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "VirtualBox VDI");

    char desc[65];
    size_t w = 0;
    for (int i = 0; i < 64 && w + 1 < sizeof(desc); i++) {
        if (buf[i] == 0) break;
        if (buf[i] >= 0x20 && buf[i] < 0x7F) desc[w++] = (char)buf[i];
    }
    desc[w] = 0;
    if (w > 0) metadata_add(out, "Description", desc);

    if (size >= 400) {
        metadata_addf(out, "Version", "%u.%u", le16(buf + 70), le16(buf + 68));
        uint32_t type = le32(buf + 76);
        metadata_add(out, "Image Type",
                     type == 1 ? "dynamic" : type == 2 ? "fixed" :
                     type == 4 ? "differencing" : "unknown");
        add_bytes(out, "Disk Size", le64(buf + 368));
        metadata_addf(out, "Block Size", "%u bytes", le32(buf + 376));
        metadata_addf(out, "Block Count", "%u", le32(buf + 384));
    }

    file_io_munmap(buf, size);
    return 0;
}

bool gpt_matches(const uint8_t *buf, size_t len) {
    return len >= 520 && memcmp(buf + 512, "EFI PART", 8) == 0;
}

int gpt_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    const uint8_t *h = buf + 512;

    metadata_add (out, "Format",  "GPT partition table");
    metadata_addf(out, "Revision", "%u.%u", le16(h + 10), le16(h + 8));

    if (size >= 512 + 92) {
        metadata_addf(out, "Header Size",     "%u bytes", le32(h + 12));
        metadata_addf(out, "First Usable LBA", "%llu",
                      (unsigned long long)le64(h + 40));
        metadata_addf(out, "Last Usable LBA",  "%llu",
                      (unsigned long long)le64(h + 48));

        const uint8_t *g = h + 56;
        metadata_addf(out, "Disk GUID",
                      "%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                      le32(g), le16(g + 4), le16(g + 6), g[8], g[9],
                      g[10], g[11], g[12], g[13], g[14], g[15]);

        metadata_addf(out, "Partition Entries", "%u", le32(h + 80));
        metadata_addf(out, "Entry Size",        "%u bytes", le32(h + 84));
    }

    if (size >= 512 && buf[510] == 0x55 && buf[511] == 0xAA) {
        metadata_add(out, "Protective MBR", "present");
    }

    file_io_munmap(buf, size);
    return 0;
}

bool extfs_matches(const uint8_t *buf, size_t len) {
    if (len < EXT_SB_OFFSET + 60) return false;
    return le16(buf + EXT_SB_OFFSET + 56) == 0xEF53;
}

int extfs_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    const uint8_t *sb = buf + EXT_SB_OFFSET;

    uint32_t feature_compat   = le32(sb + 92);
    uint32_t feature_incompat = le32(sb + 96);
    uint32_t feature_ro       = le32(sb + 100);

    const char *variant = "ext2";
    if (feature_compat & 0x0004)   variant = "ext3";
    if (feature_incompat & 0x0040) variant = "ext4";

    metadata_add (out, "Format", "Linux ext filesystem");
    metadata_add (out, "Variant", variant);

    uint32_t log_bs = le32(sb + 24);
    uint32_t bsize  = 1024u << (log_bs & 31);

    metadata_addf(out, "Block Size",   "%u bytes", bsize);
    metadata_addf(out, "Block Count",  "%u", le32(sb + 4));
    metadata_addf(out, "Inode Count",  "%u", le32(sb));
    metadata_addf(out, "Free Blocks",  "%u", le32(sb + 12));
    metadata_addf(out, "Free Inodes",  "%u", le32(sb + 16));
    add_bytes(out, "Filesystem Size", (uint64_t)le32(sb + 4) * bsize);

    char label[17];
    size_t w = 0;
    for (int i = 0; i < 16; i++) {
        if (sb[120 + i] == 0) break;
        if (sb[120 + i] >= 0x20 && sb[120 + i] < 0x7F) label[w++] = (char)sb[120 + i];
    }
    label[w] = 0;
    if (w > 0) metadata_add(out, "Volume Label", label);

    const uint8_t *u = sb + 104;
    metadata_addf(out, "UUID",
                  "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7],
                  u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);

    time_t t = (time_t)le32(sb + 44);
    struct tm tm_buf;
    char stamp[64];
    if (t > 0 && gmtime_r(&t, &tm_buf) &&
        strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S UTC", &tm_buf)) {
        metadata_add(out, "Last Mounted", stamp);
    }

    metadata_addf(out, "Mount Count", "%u", le16(sb + 52));
    if (feature_ro & 0x0001) metadata_add(out, "Sparse Super", "yes");
    if (feature_incompat & 0x0002) metadata_add(out, "Filetype in Dirents", "yes");
    if (feature_incompat & 0x0080) metadata_add(out, "64-bit", "yes");

    file_io_munmap(buf, size);
    return 0;
}
