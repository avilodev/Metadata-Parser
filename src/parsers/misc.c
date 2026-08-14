#include "parsers/misc.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "byteorder.h"
#include "file_io.h"

#define MAP_OR_FAIL(path, buf, size) \
    size_t size = 0; \
    uint8_t *buf = file_io_mmap(path, &size); \
    if (!buf) return -1

static void add_utc(MetadataList *out, const char *key, time_t t) {
    struct tm tm_buf;
    char stamp[64];
    if (t <= 0) return;
    if (!gmtime_r(&t, &tm_buf)) return;
    if (strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S UTC", &tm_buf) == 0) return;
    metadata_add(out, key, stamp);
}

bool bplist_matches(const uint8_t *buf, size_t len) {
    return len >= 8 && memcmp(buf, "bplist", 6) == 0;
}

int bplist_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    char ver[3] = { (char)buf[6], (char)buf[7], 0 };
    metadata_add(out, "Format",  "Apple binary property list");
    metadata_add(out, "Version", ver);

    if (size >= 32) {
        const uint8_t *tr = buf + size - 32;
        metadata_addf(out, "Offset Size",   "%u bytes", tr[6]);
        metadata_addf(out, "Reference Size", "%u bytes", tr[7]);
        metadata_addf(out, "Object Count",  "%llu", (unsigned long long)be64(tr + 8));
        metadata_addf(out, "Root Object",   "%llu", (unsigned long long)be64(tr + 16));
    }

    file_io_munmap(buf, size);
    return 0;
}

bool midi_matches(const uint8_t *buf, size_t len) {
    return len >= 8 && memcmp(buf, "MThd", 4) == 0 && be32(buf + 4) == 6;
}

int midi_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "Standard MIDI");

    if (size >= 14) {
        uint16_t type     = be16(buf + 8);
        uint16_t ntracks  = be16(buf + 10);
        uint16_t division = be16(buf + 12);

        static const char *TYPE[] = {
            "0 (single track)", "1 (simultaneous tracks)", "2 (independent tracks)",
        };
        if (type < 3) metadata_add(out, "MIDI Type", TYPE[type]);
        metadata_addf(out, "Track Count", "%u", ntracks);

        if (division & 0x8000) {
            metadata_addf(out, "Timing", "SMPTE %d fps, %u ticks/frame",
                          -(int8_t)(division >> 8), division & 0xFF);
        } else {
            metadata_addf(out, "Timing", "%u ticks per quarter note", division);
        }

        size_t off = 14;
        int found = 0;
        while (off + 8 <= size && found < 16) {
            if (memcmp(buf + off, "MTrk", 4) != 0) break;
            uint32_t tlen = be32(buf + off + 4);
            if (tlen > size - off - 8) break;

            const uint8_t *t = buf + off + 8;
            for (uint32_t i = 0; i + 3 < tlen && i < 512; i++) {
                if (t[i] != 0xFF) continue;
                uint8_t meta = t[i + 1];
                uint8_t mlen = t[i + 2];
                if ((meta != 0x03 && meta != 0x01 && meta != 0x02) || mlen == 0) continue;
                if (i + 3 + mlen > tlen) break;

                char text[128];
                size_t n = mlen < sizeof(text) - 1 ? mlen : sizeof(text) - 1;
                size_t w = 0;
                for (size_t k = 0; k < n; k++) {
                    if (t[i + 3 + k] >= 0x20 && t[i + 3 + k] < 0x7F) {
                        text[w++] = (char)t[i + 3 + k];
                    }
                }
                text[w] = 0;
                if (w == 0) continue;
                metadata_add(out, meta == 0x03 ? "Track Name"
                                : meta == 0x02 ? "Copyright" : "Text", text);
                break;
            }
            found++;
            off += 8 + tlen;
        }
    }

    file_io_munmap(buf, size);
    return 0;
}

bool au_matches(const uint8_t *buf, size_t len) {
    return len >= 4 && memcmp(buf, ".snd", 4) == 0;
}

int au_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "Sun/NeXT audio");

    if (size >= 24) {
        static const struct { uint32_t id; const char *name; } ENC[] = {
            { 1, "8-bit mu-law" }, { 2, "8-bit linear PCM" },
            { 3, "16-bit linear PCM" }, { 4, "24-bit linear PCM" },
            { 5, "32-bit linear PCM" }, { 6, "32-bit float" },
            { 7, "64-bit float" }, { 27, "8-bit A-law" }, { 0, NULL },
        };

        uint32_t enc  = be32(buf + 12);
        uint32_t rate = be32(buf + 16);
        uint32_t ch   = be32(buf + 20);
        uint32_t dlen = be32(buf + 8);

        for (int i = 0; ENC[i].name; i++) {
            if (ENC[i].id == enc) {
                metadata_add(out, "Encoding", ENC[i].name);
                break;
            }
        }
        metadata_addf(out, "Sample Rate", "%u Hz", rate);
        metadata_addf(out, "Channels",    "%u", ch);
        if (dlen != 0xFFFFFFFFu) {
            metadata_addf(out, "Data Size", "%u bytes", dlen);
            if (rate > 0 && ch > 0) {
                metadata_addf(out, "Duration", "%.2f s",
                              (double)dlen / ((double)rate * ch * 2.0));
            }
        }
    }

    file_io_munmap(buf, size);
    return 0;
}

bool rdb_matches(const uint8_t *buf, size_t len) {
    return len >= 9 && memcmp(buf, "REDIS", 5) == 0
        && buf[5] >= '0' && buf[5] <= '9';
}

int rdb_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    char ver[5] = { (char)buf[5], (char)buf[6], (char)buf[7], (char)buf[8], 0 };
    metadata_add(out, "Format",      "Redis database dump");
    metadata_add(out, "RDB Version", ver);

    file_io_munmap(buf, size);
    return 0;
}

bool jks_matches(const uint8_t *buf, size_t len) {
    if (len < 8) return false;
    uint32_t m = be32(buf);
    return m == 0xFEEDFEEDu || m == 0xCECECECEu;
}

int jks_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add (out, "Format",
                  be32(buf) == 0xFEEDFEEDu ? "Java KeyStore (JKS)" : "Java KeyStore (JCEKS)");
    metadata_addf(out, "Store Version", "%u", be32(buf + 4));
    if (size >= 12) metadata_addf(out, "Entry Count", "%u", be32(buf + 8));

    file_io_munmap(buf, size);
    return 0;
}

bool torrent_matches(const uint8_t *buf, size_t len) {
    if (len < 11) return false;
    if (buf[0] != 'd') return false;
    return memcmp(buf + 1, "8:announce", 10) == 0
        || memcmp(buf + 1, "10:created ", 11) == 0
        || memcmp(buf + 1, "13:creation d", 13) == 0
        || memcmp(buf + 1, "4:info", 6) == 0;
}

static bool bencode_string(const uint8_t *buf, size_t size, size_t at,
                           const char *key, char *dst, size_t dstsz) {
    char needle[64];
    int n = snprintf(needle, sizeof(needle), "%zu:%s", strlen(key), key);
    if (n <= 0) return false;
    size_t nlen = (size_t)n;

    for (size_t i = at; i + nlen < size; i++) {
        if (memcmp(buf + i, needle, nlen) != 0) continue;
        size_t v = i + nlen;
        size_t vlen = 0;
        if (v >= size || buf[v] < '0' || buf[v] > '9') continue;
        while (v < size && buf[v] >= '0' && buf[v] <= '9') {
            vlen = vlen * 10 + (size_t)(buf[v] - '0');
            v++;
        }
        if (v >= size || buf[v] != ':' || vlen == 0) continue;
        v++;
        if (v + vlen > size) continue;
        size_t copy = vlen < dstsz - 1 ? vlen : dstsz - 1;
        size_t w = 0;
        for (size_t k = 0; k < copy; k++) {
            if (buf[v + k] >= 0x20 && buf[v + k] < 0x7F) dst[w++] = (char)buf[v + k];
        }
        dst[w] = 0;
        return w > 0;
    }
    return false;
}

static bool bencode_int(const uint8_t *buf, size_t size, const char *key, long long *val) {
    char needle[64];
    int n = snprintf(needle, sizeof(needle), "%zu:%s", strlen(key), key);
    if (n <= 0) return false;
    size_t nlen = (size_t)n;

    for (size_t i = 0; i + nlen < size; i++) {
        if (memcmp(buf + i, needle, nlen) != 0) continue;
        size_t v = i + nlen;
        if (v >= size || buf[v] != 'i') continue;
        v++;
        long long acc = 0;
        bool any = false;
        while (v < size && buf[v] >= '0' && buf[v] <= '9') {
            acc = acc * 10 + (buf[v] - '0');
            any = true;
            v++;
        }
        if (any && v < size && buf[v] == 'e') {
            *val = acc;
            return true;
        }
    }
    return false;
}

int torrent_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "BitTorrent metainfo");

    char val[512];
    if (bencode_string(buf, size, 0, "announce",   val, sizeof(val))) metadata_add(out, "Tracker",    val);
    if (bencode_string(buf, size, 0, "name",       val, sizeof(val))) metadata_add(out, "Name",       val);
    if (bencode_string(buf, size, 0, "comment",    val, sizeof(val))) metadata_add(out, "Comment",    val);
    if (bencode_string(buf, size, 0, "created by", val, sizeof(val))) metadata_add(out, "Created By", val);
    if (bencode_string(buf, size, 0, "encoding",   val, sizeof(val))) metadata_add(out, "Encoding",   val);

    long long n = 0;
    if (bencode_int(buf, size, "creation date", &n)) add_utc(out, "Created", (time_t)n);
    if (bencode_int(buf, size, "piece length",  &n)) metadata_addf(out, "Piece Length", "%lld bytes", n);
    if (bencode_int(buf, size, "length",        &n)) metadata_addf(out, "Content Length", "%lld bytes", n);
    if (bencode_int(buf, size, "private",       &n)) metadata_add(out, "Private", n ? "yes" : "no");

    file_io_munmap(buf, size);
    return 0;
}

bool shebang_matches(const uint8_t *buf, size_t len) {
    return len >= 3 && buf[0] == '#' && buf[1] == '!'
        && (buf[2] == '/' || buf[2] == ' ');
}

int shebang_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "script with shebang");

    char line[256];
    size_t w = 0;
    for (size_t i = 2; i < size && buf[i] != '\n' && w + 1 < sizeof(line); i++) {
        if (buf[i] == '\r') break;
        if (buf[i] >= 0x20 && buf[i] < 0x7F) line[w++] = (char)buf[i];
    }
    line[w] = 0;

    while (w > 0 && line[w - 1] == ' ') line[--w] = 0;
    if (w > 0) {
        metadata_add(out, "Interpreter Line", line);

        char *sp = strchr(line, ' ');
        if (sp) *sp = 0;
        const char *slash = strrchr(line, '/');
        metadata_add(out, "Interpreter", slash ? slash + 1 : line);
        if (sp) metadata_add(out, "Interpreter Args", sp + 1);
    }

    size_t lines = 0;
    for (size_t i = 0; i < size; i++) {
        if (buf[i] == '\n') lines++;
    }
    metadata_addf(out, "Line Count", "%zu", lines);

    file_io_munmap(buf, size);
    return 0;
}

bool lnk_matches(const uint8_t *buf, size_t len) {
    static const uint8_t CLSID[16] = {
        0x01, 0x14, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46,
    };
    if (len < 20) return false;
    if (le32(buf) != 0x0000004Cu) return false;
    return memcmp(buf + 4, CLSID, 16) == 0;
}

static void add_filetime(MetadataList *out, const char *key, uint64_t ft) {
    if (ft == 0) return;
    time_t t = (time_t)(ft / 10000000ULL) - 11644473600LL;
    add_utc(out, key, t);
}

int lnk_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "Windows shortcut");

    if (size >= 76) {
        uint32_t flags = le32(buf + 20);
        uint32_t attrs = le32(buf + 24);

        add_filetime(out, "Target Created",  le64(buf + 28));
        add_filetime(out, "Target Accessed", le64(buf + 36));
        add_filetime(out, "Target Modified", le64(buf + 44));
        metadata_addf(out, "Target Size", "%u bytes", le32(buf + 52));

        if (attrs & 0x0001) metadata_add(out, "Target Attribute", "read-only");
        if (attrs & 0x0002) metadata_add(out, "Target Attribute", "hidden");
        if (attrs & 0x0010) metadata_add(out, "Target Attribute", "directory");

        if (flags & 0x0001) metadata_add(out, "Has", "target ID list");
        if (flags & 0x0002) metadata_add(out, "Has", "link info");
        if (flags & 0x0004) metadata_add(out, "Has", "name string");
        if (flags & 0x0008) metadata_add(out, "Has", "relative path");
        if (flags & 0x0010) metadata_add(out, "Has", "working directory");
        if (flags & 0x0020) metadata_add(out, "Has", "command line arguments");
        if (flags & 0x0040) metadata_add(out, "Has", "icon location");

        uint32_t show = le32(buf + 56);
        metadata_add(out, "Window State",
                     show == 3 ? "maximized" : show == 7 ? "minimized" : "normal");
    }

    file_io_munmap(buf, size);
    return 0;
}

bool pem_matches(const uint8_t *buf, size_t len) {
    return len >= 11 && memcmp(buf, "-----BEGIN ", 11) == 0;
}

int pem_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "PEM");

    size_t blocks = 0;
    for (size_t i = 0; i + 11 <= size && blocks < 64; i++) {
        if (memcmp(buf + i, "-----BEGIN ", 11) != 0) continue;

        char label[96];
        size_t w = 0;
        size_t k = i + 11;
        while (k < size && buf[k] != '-' && buf[k] != '\n' && w + 1 < sizeof(label)) {
            if (buf[k] >= 0x20 && buf[k] < 0x7F) label[w++] = (char)buf[k];
            k++;
        }
        label[w] = 0;
        if (w > 0) metadata_add(out, blocks == 0 ? "Block Type" : "Also Contains", label);
        blocks++;
        i = k;
    }
    metadata_addf(out, "Block Count", "%zu", blocks);

    file_io_munmap(buf, size);
    return 0;
}

bool gitpack_matches(const uint8_t *buf, size_t len) {
    if (len < 12) return false;
    if (memcmp(buf, "PACK", 4) != 0) return false;
    uint32_t v = be32(buf + 4);
    return v == 2 || v == 3;
}

int gitpack_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add (out, "Format",       "Git packfile");
    metadata_addf(out, "Pack Version", "%u", be32(buf + 4));
    metadata_addf(out, "Object Count", "%u", be32(buf + 8));

    if (size >= 20) {
        char sha[41];
        for (int i = 0; i < 20; i++) {
            snprintf(sha + i * 2, 3, "%02x", buf[size - 20 + i]);
        }
        metadata_add(out, "Pack Checksum", sha);
    }

    file_io_munmap(buf, size);
    return 0;
}
