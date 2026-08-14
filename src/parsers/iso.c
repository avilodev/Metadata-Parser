#include "parsers/iso.h"

#include <stdio.h>
#include <string.h>

#include "byteorder.h"
#include "file_io.h"

#define ISO_SECTOR      2048
#define ISO_FIRST_VD    16
#define ISO_MAX_VD      64
#define ISO_PVD_OFFSET  (ISO_FIRST_VD * ISO_SECTOR)

static void add_strd(MetadataList *out, const char *key,
                     const uint8_t *p, size_t n) {
    char tmp[256];
    if (n >= sizeof(tmp)) n = sizeof(tmp) - 1;

    size_t w = 0;
    for (size_t i = 0; i < n; i++) {
        if (p[i] >= 0x20 && p[i] < 0x7F) tmp[w++] = (char)p[i];
    }
    while (w > 0 && tmp[w - 1] == ' ') w--;
    tmp[w] = 0;

    if (w == 0) return;
    bool only_underscore = true;
    for (size_t i = 0; i < w; i++) {
        if (tmp[i] != '_' && tmp[i] != ' ') {
            only_underscore = false;
            break;
        }
    }
    if (only_underscore) return;
    metadata_add(out, key, tmp);
}

static void add_dstamp(MetadataList *out, const char *key, const uint8_t *p) {
    for (int i = 0; i < 16; i++) {
        if (p[i] < '0' || p[i] > '9') return;
    }
    if (memcmp(p, "0000000000000000", 16) == 0) return;

    int tz = (int)(int8_t)p[16];
    char sign = tz < 0 ? '-' : '+';
    int off = tz < 0 ? -tz : tz;

    metadata_addf(out, key,
                  "%.4s-%.2s-%.2s %.2s:%.2s:%.2s %c%02d:%02d",
                  p, p + 4, p + 6, p + 8, p + 10, p + 12,
                  sign, (off * 15) / 60, (off * 15) % 60);
}

static void add_size(MetadataList *out, const char *key, uint64_t bytes) {
    static const char *UNIT[] = { "bytes", "KB", "MB", "GB", "TB" };
    double v = (double)bytes;
    int u = 0;
    while (v >= 1024.0 && u < 4) {
        v /= 1024.0;
        u++;
    }
    if (u == 0) metadata_addf(out, key, "%llu bytes", (unsigned long long)bytes);
    else        metadata_addf(out, key, "%.1f %s (%llu bytes)",
                              v, UNIT[u], (unsigned long long)bytes);
}

bool iso9660_matches(const uint8_t *buf, size_t len) {
    if (len < ISO_PVD_OFFSET + 6) return false;
    const uint8_t *vd = buf + ISO_PVD_OFFSET;
    return memcmp(vd + 1, "CD001", 5) == 0;
}

static bool joliet_escape(const uint8_t *esc, int *level) {
    if (esc[0] != 0x25 || esc[1] != 0x2F) return false;
    switch (esc[2]) {
        case 0x40: *level = 1; return true;
        case 0x43: *level = 2; return true;
        case 0x45: *level = 3; return true;
    }
    return false;
}

static void parse_pvd(const uint8_t *vd, MetadataList *out) {
    add_strd(out, "Volume Name",     vd + 40,  32);
    add_strd(out, "System ID",       vd + 8,   32);
    add_strd(out, "Volume Set",      vd + 190, 128);
    add_strd(out, "Publisher",       vd + 318, 128);
    add_strd(out, "Data Preparer",   vd + 446, 128);
    add_strd(out, "Application",     vd + 574, 128);
    add_strd(out, "Copyright File",  vd + 702, 37);
    add_strd(out, "Abstract File",   vd + 739, 37);
    add_strd(out, "Bibliographic File", vd + 776, 37);

    uint32_t blocks    = le32(vd + 80);
    uint16_t block_len = le16(vd + 128);

    metadata_addf(out, "Logical Block Size", "%u bytes", block_len);
    metadata_addf(out, "Volume Blocks",      "%u", blocks);
    add_size(out, "Volume Size", (uint64_t)blocks * block_len);

    uint16_t set_size = le16(vd + 120);
    uint16_t seq      = le16(vd + 124);
    if (set_size > 1) metadata_addf(out, "Volume Set Size", "%u", set_size);
    if (seq > 1)      metadata_addf(out, "Volume Sequence", "%u", seq);

    metadata_addf(out, "Path Table Size", "%u bytes", le32(vd + 132));
    metadata_addf(out, "File Structure Version", "%u", vd[881]);

    add_dstamp(out, "Volume Created",    vd + 813);
    add_dstamp(out, "Volume Modified",   vd + 830);
    add_dstamp(out, "Volume Expires",    vd + 847);
    add_dstamp(out, "Volume Effective",  vd + 864);
}

static void check_rock_ridge(const uint8_t *buf, size_t size,
                             const uint8_t *vd, MetadataList *out) {
    uint32_t root_lba = le32(vd + 156 + 2);
    uint16_t block_len = le16(vd + 128);
    if (block_len == 0) return;

    uint64_t off = (uint64_t)root_lba * block_len;
    if (off + 256 > size) return;

    const uint8_t *rec = buf + off;
    uint8_t rec_len = rec[0];
    if (rec_len < 34 || off + rec_len > size) return;

    uint8_t name_len = rec[32];
    size_t sys_off = 33 + name_len + ((name_len & 1) ? 0 : 1);
    if (sys_off + 4 > rec_len) return;

    const uint8_t *sys = rec + sys_off;
    size_t sys_len = rec_len - sys_off;

    for (size_t i = 0; i + 2 <= sys_len; i++) {
        if (memcmp(sys + i, "SP", 2) == 0) {
            metadata_add(out, "Rock Ridge", "present (POSIX extensions)");
            return;
        }
        if (memcmp(sys + i, "RR", 2) == 0) {
            metadata_add(out, "Rock Ridge", "present");
            return;
        }
    }
}

int iso9660_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    metadata_add(out, "Format", "ISO 9660");

    bool have_pvd = false;
    int  joliet   = 0;
    int  descriptors = 0;
    const char *udf = NULL;

    for (int i = 0; i < ISO_MAX_VD; i++) {
        size_t off = (size_t)(ISO_FIRST_VD + i) * ISO_SECTOR;
        if (off + ISO_SECTOR > size) break;

        const uint8_t *vd = buf + off;
        const uint8_t *id = vd + 1;

        if (memcmp(id, "BEA01", 5) == 0) {
            descriptors++;
            continue;
        }
        if (memcmp(id, "NSR02", 5) == 0) { udf = "UDF 1.02 bridge"; descriptors++; continue; }
        if (memcmp(id, "NSR03", 5) == 0) { udf = "UDF 2.00+ bridge"; descriptors++; continue; }
        if (memcmp(id, "TEA01", 5) == 0) { descriptors++; continue; }
        if (memcmp(id, "CD001", 5) != 0) break;

        descriptors++;
        uint8_t type = vd[0];

        if (type == 0) {
            add_strd(out, "Boot System", vd + 7, 32);
            if (memcmp(vd + 7, "EL TORITO SPECIFICATION", 23) == 0) {
                metadata_add(out, "Bootable", "yes (El Torito)");
            }
        } else if (type == 1 && !have_pvd) {
            have_pvd = true;
            parse_pvd(vd, out);
            check_rock_ridge(buf, size, vd, out);
        } else if (type == 2) {
            int level = 0;
            if (joliet_escape(vd + 88, &level)) {
                metadata_addf(out, "Joliet", "level %d", level);
                joliet = level;
            } else {
                metadata_add(out, "Supplementary Volume", "present");
            }
        } else if (type == 255) {
            break;
        }
    }

    if (udf) metadata_add(out, "UDF", udf);
    if (!joliet && have_pvd) metadata_add(out, "Joliet", "absent");
    metadata_addf(out, "Volume Descriptors", "%d", descriptors);

    file_io_munmap(buf, size);
    return 0;
}
