#include "scan.h"

#include <stdbool.h>
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "parsers/exif.h"
#include "parsers/icc.h"
#include "parsers/id3.h"
#include "parsers/iptc.h"
#include "parsers/xmp.h"

#define SCAN_MAX_HITS 4

static size_t find_bytes(const uint8_t *hay, size_t hlen,
                         const void *needle, size_t nlen, size_t from) {
    if (nlen == 0 || hlen < nlen) return hlen;
    const uint8_t *n = (const uint8_t *)needle;
    for (size_t i = from; i + nlen <= hlen; i++) {
        const uint8_t *q = memchr(hay + i, n[0], hlen - nlen - i + 1);
        if (!q) return hlen;
        i = (size_t)(q - hay);
        if (memcmp(q, n, nlen) == 0) return i;
    }
    return hlen;
}

static void merge_into(MetadataList *out, void (*fn)(const uint8_t *, size_t, MetadataList *),
                       const uint8_t *p, size_t len) {
    MetadataList tmp;
    metadata_init(&tmp);
    fn(p, len, &tmp);
    metadata_merge_unique(out, &tmp);
    metadata_free(&tmp);
}

static void exif_block(const uint8_t *p, size_t len, MetadataList *out) {
    exif_parse_tiff(p, len, out);
}

static bool tiff_header_at(const uint8_t *p, size_t len) {
    if (len < 4) return false;
    if (memcmp(p, "II\x2A\x00", 4) == 0) return true;
    if (memcmp(p, "MM\x00\x2A", 4) == 0) return true;
    return false;
}

static int scan_exif(const uint8_t *buf, size_t size, MetadataList *out) {
    static const uint8_t SIG[6] = { 'E', 'x', 'i', 'f', 0, 0 };
    int hits = 0;
    size_t at = 0;

    while (hits < SCAN_MAX_HITS) {
        at = find_bytes(buf, size, SIG, sizeof(SIG), at);
        if (at >= size) break;
        size_t tiff = at + sizeof(SIG);
        if (tiff < size && tiff_header_at(buf + tiff, size - tiff)) {
            merge_into(out, exif_block, buf + tiff, size - tiff);
            hits++;
        }
        at++;
    }
    return hits;
}

static int scan_xmp(const uint8_t *buf, size_t size, MetadataList *out) {
    static const char OPEN[]  = "<x:xmpmeta";
    static const char CLOSE[] = "</x:xmpmeta>";
    int hits = 0;
    size_t at = 0;

    while (hits < SCAN_MAX_HITS) {
        at = find_bytes(buf, size, OPEN, sizeof(OPEN) - 1, at);
        if (at >= size) break;
        size_t end = find_bytes(buf, size, CLOSE, sizeof(CLOSE) - 1, at);
        if (end >= size) break;
        size_t len = end + sizeof(CLOSE) - 1 - at;
        merge_into(out, xmp_parse, buf + at, len);
        hits++;
        at = end + 1;
    }
    return hits;
}

static int scan_icc(const uint8_t *buf, size_t size, MetadataList *out) {
    int hits = 0;
    size_t at = 0;

    while (hits < SCAN_MAX_HITS) {
        at = find_bytes(buf, size, "acsp", 4, at);
        if (at >= size) break;
        if (at >= 36) {
            const uint8_t *start = buf + at - 36;
            size_t avail = size - (at - 36);
            if (icc_looks_valid(start, avail)) {
                merge_into(out, icc_parse, start, avail);
                hits++;
            }
        }
        at++;
    }
    return hits;
}

static int scan_irb(const uint8_t *buf, size_t size, MetadataList *out) {
    int hits = 0;
    size_t at = 0;

    while (hits < SCAN_MAX_HITS) {
        at = find_bytes(buf, size, "8BIM", 4, at);
        if (at >= size) break;
        if (iptc_irb_looks_valid(buf + at, size - at)) {
            MetadataList tmp;
            metadata_init(&tmp);
            size_t used = iptc_parse_irb(buf + at, size - at, &tmp);
            metadata_merge_unique(out, &tmp);
            metadata_free(&tmp);
            hits++;
            at += used > 4 ? used : 4;
        } else {
            at++;
        }
    }
    return hits;
}

static int scan_id3(const uint8_t *buf, size_t size, MetadataList *out) {
    int hits = 0;
    size_t at = 0;

    while (hits < SCAN_MAX_HITS) {
        at = find_bytes(buf, size, "ID3", 3, at);
        if (at >= size) break;
        if (id3v2_looks_valid(buf + at, size - at)) {
            uint32_t tag = id3_synchsafe(buf + at + 6);
            size_t   end = at + 10 + (size_t)tag;
            if (end > size) end = size;
            merge_into(out, id3v2_parse, buf + at, end - at);
            hits++;
            at = end;
        } else {
            at++;
        }
    }

    if (size >= 128) {
        const uint8_t *v1 = buf + size - 128;
        if (v1[0] == 'T' && v1[1] == 'A' && v1[2] == 'G') {
            MetadataList tmp;
            metadata_init(&tmp);
            id3v1_parse(v1, &tmp);
            metadata_merge_unique(out, &tmp);
            metadata_free(&tmp);
            hits++;
        }
    }
    return hits;
}

void scan_embedded(const uint8_t *buf, size_t size, MetadataList *out) {
    if (!buf || size == 0) return;

    char summary[128];
    size_t w = 0;

    static const struct {
        const char *label;
        int (*fn)(const uint8_t *, size_t, MetadataList *);
    } PASSES[] = {
        { "EXIF", scan_exif },
        { "XMP",  scan_xmp  },
        { "ICC",  scan_icc  },
        { "IPTC", scan_irb  },
        { "ID3",  scan_id3  },
    };

    for (size_t i = 0; i < sizeof(PASSES) / sizeof(PASSES[0]); i++) {
        if (PASSES[i].fn(buf, size, out) <= 0) continue;
        int n = snprintf(summary + w, sizeof(summary) - w,
                         "%s%s", w ? ", " : "", PASSES[i].label);
        if (n > 0 && (size_t)n < sizeof(summary) - w) w += (size_t)n;
    }

    if (w > 0) metadata_add(out, "Embedded Metadata", summary);
}

static const char *file_kind(mode_t m) {
    if (S_ISREG(m))  return "regular file";
    if (S_ISDIR(m))  return "directory";
    if (S_ISLNK(m))  return "symbolic link";
    if (S_ISFIFO(m)) return "FIFO";
    if (S_ISSOCK(m)) return "socket";
    if (S_ISBLK(m))  return "block device";
    if (S_ISCHR(m))  return "character device";
    return "unknown";
}

static void perm_string(mode_t m, char *dst) {
    static const char RWX[] = "rwx";
    for (int i = 0; i < 9; i++) {
        dst[i] = (m & (1 << (8 - i))) ? RWX[i % 3] : '-';
    }
    if (m & S_ISUID) dst[2] = (m & S_IXUSR) ? 's' : 'S';
    if (m & S_ISGID) dst[5] = (m & S_IXGRP) ? 's' : 'S';
    if (m & S_ISVTX) dst[8] = (m & S_IXOTH) ? 't' : 'T';
    dst[9] = 0;
}

static void add_time(MetadataList *out, const char *key, time_t t) {
    struct tm tm_buf;
    char stamp[64];
    if (!localtime_r(&t, &tm_buf)) return;
    if (strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S %z", &tm_buf) == 0) return;
    metadata_add(out, key, stamp);
}

static void add_owner(MetadataList *out, uid_t uid, gid_t gid) {
    char buf[1024];
    struct passwd pw, *pw_res = NULL;
    struct group  gr, *gr_res = NULL;

    if (getpwuid_r(uid, &pw, buf, sizeof(buf), &pw_res) == 0 && pw_res) {
        metadata_addf(out, "File Owner", "%s (%u)", pw.pw_name, (unsigned)uid);
    } else {
        metadata_addf(out, "File Owner", "%u", (unsigned)uid);
    }

    if (getgrgid_r(gid, &gr, buf, sizeof(buf), &gr_res) == 0 && gr_res) {
        metadata_addf(out, "File Group", "%s (%u)", gr.gr_name, (unsigned)gid);
    } else {
        metadata_addf(out, "File Group", "%u", (unsigned)gid);
    }
}

void scan_fileinfo(const char *path, MetadataList *out) {
    struct stat st;
    if (lstat(path, &st) != 0) return;

    const char *base = strrchr(path, '/');
    metadata_add(out, "File Name", base ? base + 1 : path);

    if (S_ISLNK(st.st_mode)) {
        char target[4096];
        ssize_t n = readlink(path, target, sizeof(target) - 1);
        if (n > 0) {
            target[n] = 0;
            metadata_add(out, "Symlink Target", target);
        }
        if (stat(path, &st) != 0) return;
    }

    char perms[10];
    perm_string(st.st_mode, perms);

    metadata_add (out, "File Type",        file_kind(st.st_mode));
    metadata_addf(out, "File Size",        "%zu bytes", (size_t)st.st_size);
    metadata_addf(out, "File Permissions", "%04o (%s)",
                  (unsigned)(st.st_mode & 07777), perms);
    add_owner(out, st.st_uid, st.st_gid);
    metadata_addf(out, "Hard Links",       "%lu", (unsigned long)st.st_nlink);
    add_time(out, "File Modified", st.st_mtime);
    add_time(out, "File Accessed", st.st_atime);
    add_time(out, "File Changed",  st.st_ctime);
}
