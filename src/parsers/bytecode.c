#include "parsers/bytecode.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "byteorder.h"
#include "file_io.h"

#define MAP_OR_FAIL(path, buf, size) \
    size_t size = 0; \
    uint8_t *buf = file_io_mmap(path, &size); \
    if (!buf) return -1

bool wasm_matches(const uint8_t *buf, size_t len) {
    return len >= 8 && buf[0] == 0x00 && memcmp(buf + 1, "asm", 3) == 0;
}

static uint64_t leb128(const uint8_t *p, size_t len, size_t *off) {
    uint64_t v = 0;
    int shift = 0;
    while (*off < len && shift < 64) {
        uint8_t b = p[*off];
        (*off)++;
        v |= (uint64_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) break;
        shift += 7;
    }
    return v;
}

int wasm_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    static const char *SECTION[] = {
        "custom", "type", "import", "function", "table", "memory", "global",
        "export", "start", "element", "code", "data", "data count",
    };

    metadata_add (out, "Format",  "WebAssembly");
    metadata_addf(out, "Version", "%u", le32(buf + 4));

    size_t off = 8;
    int sections = 0;
    while (off < size && sections < 256) {
        uint8_t id = buf[off++];
        uint64_t slen = leb128(buf, size, &off);
        if (slen > size - off) break;

        const char *name = id < sizeof(SECTION) / sizeof(SECTION[0])
                         ? SECTION[id] : "unknown";

        if (id == 0) {
            size_t noff = off;
            uint64_t nlen = leb128(buf, size, &noff);
            if (nlen > 0 && nlen < 64 && noff + nlen <= size) {
                char cname[64];
                memcpy(cname, buf + noff, (size_t)nlen);
                cname[nlen] = 0;
                metadata_addf(out, "Custom Section", "%s (%llu bytes)",
                              cname, (unsigned long long)slen);
            }
        } else if (id == 2 || id == 3 || id == 7) {
            size_t coff = off;
            uint64_t count = leb128(buf, size, &coff);
            char key[32];
            snprintf(key, sizeof(key), "%c%s Count",
                     (char)(name[0] - 32), name + 1);
            metadata_addf(out, key, "%llu", (unsigned long long)count);
        }

        sections++;
        off += slen;
    }
    metadata_addf(out, "Section Count", "%d", sections);

    file_io_munmap(buf, size);
    return 0;
}

bool dex_matches(const uint8_t *buf, size_t len) {
    if (len < 8) return false;
    if (memcmp(buf, "dex\n", 4) != 0) return false;
    return buf[7] == 0x00;
}

int dex_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    char ver[4] = {0};
    memcpy(ver, buf + 4, 3);

    metadata_add (out, "Format",      "Android DEX");
    metadata_add (out, "DEX Version", ver);

    if (size >= 112) {
        char sha[41];
        for (int i = 0; i < 20; i++) snprintf(sha + i * 2, 3, "%02x", buf[12 + i]);
        metadata_add (out, "SHA-1 Signature", sha);
        metadata_addf(out, "Checksum",        "0x%08x", le32(buf + 8));
        metadata_addf(out, "Declared Size",   "%u bytes", le32(buf + 32));
        metadata_add (out, "Endianness",
                      le32(buf + 40) == 0x12345678u ? "little-endian" : "big-endian");
        metadata_addf(out, "String Count",    "%u", le32(buf + 56));
        metadata_addf(out, "Type Count",      "%u", le32(buf + 64));
        metadata_addf(out, "Prototype Count", "%u", le32(buf + 72));
        metadata_addf(out, "Field Count",     "%u", le32(buf + 80));
        metadata_addf(out, "Method Count",    "%u", le32(buf + 88));
        metadata_addf(out, "Class Count",     "%u", le32(buf + 96));
    }

    file_io_munmap(buf, size);
    return 0;
}

bool pyc_matches(const uint8_t *buf, size_t len) {
    if (len < 16) return false;
    if (buf[2] != 0x0D || buf[3] != 0x0A) return false;
    uint16_t m = le16(buf);
    return (m >= 3000 && m <= 3700) || (m >= 20121 && m <= 62300);
}

int pyc_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    static const struct { uint16_t magic; const char *ver; } PY[] = {
        { 62211, "2.7" }, { 3010, "3.0" }, { 3151, "3.1" }, { 3180, "3.2" },
        { 3230, "3.3" }, { 3310, "3.4" }, { 3351, "3.5" }, { 3379, "3.6" },
        { 3394, "3.7" }, { 3413, "3.8" }, { 3425, "3.9" }, { 3439, "3.10" },
        { 3495, "3.11" }, { 3531, "3.12" }, { 3571, "3.13" }, { 0, NULL },
    };

    uint16_t magic = le16(buf);
    metadata_add (out, "Format",       "Python bytecode");
    metadata_addf(out, "Magic Number", "%u", magic);

    for (int i = 0; PY[i].ver; i++) {
        if (PY[i].magic == magic) {
            metadata_add(out, "Python Version", PY[i].ver);
            break;
        }
    }

    if (size >= 16) {
        uint32_t flags = le32(buf + 4);
        bool hash_based = (flags & 0x01) != 0;
        metadata_add(out, "Invalidation", hash_based ? "hash-based" : "timestamp");

        if (!hash_based) {
            time_t t = (time_t)le32(buf + 8);
            struct tm tm_buf;
            char stamp[64];
            if (gmtime_r(&t, &tm_buf) &&
                strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S UTC", &tm_buf)) {
                metadata_add(out, "Source Modified", stamp);
            }
            metadata_addf(out, "Source Size", "%u bytes", le32(buf + 12));
        }
    }

    file_io_munmap(buf, size);
    return 0;
}

bool llvmbc_matches(const uint8_t *buf, size_t len) {
    if (len >= 4 && memcmp(buf, "BC\xC0\xDE", 4) == 0) return true;
    if (len >= 4 && le32(buf) == 0x0B17C0DEu)          return true;
    return false;
}

int llvmbc_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "LLVM bitcode");
    if (le32(buf) == 0x0B17C0DEu) {
        metadata_add(out, "Container", "bitcode wrapper");
        if (size >= 20) {
            metadata_addf(out, "Bitcode Offset", "%u", le32(buf + 8));
            metadata_addf(out, "Bitcode Size",   "%u bytes", le32(buf + 12));
            metadata_addf(out, "CPU Type",       "0x%08x", le32(buf + 16));
        }
    } else {
        metadata_add(out, "Container", "raw bitstream");
    }

    file_io_munmap(buf, size);
    return 0;
}
