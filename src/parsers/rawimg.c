#include "parsers/rawimg.h"

#include <stdio.h>
#include <string.h>

#include "byteorder.h"
#include "file_io.h"

#define MAP_OR_FAIL(path, buf, size) \
    size_t size = 0; \
    uint8_t *buf = file_io_mmap(path, &size); \
    if (!buf) return -1

bool qoi_matches(const uint8_t *buf, size_t len) {
    return len >= 4 && memcmp(buf, "qoif", 4) == 0;
}

int qoi_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "QOI");
    if (size >= 14) {
        metadata_addf(out, "Width",    "%u", be32(buf + 4));
        metadata_addf(out, "Height",   "%u", be32(buf + 8));
        metadata_addf(out, "Channels", "%u%s", buf[12],
                      buf[12] == 3 ? " (RGB)" : buf[12] == 4 ? " (RGBA)" : "");
        metadata_add (out, "Color Space",
                      buf[13] == 0 ? "sRGB with linear alpha" : "all channels linear");
    }

    file_io_munmap(buf, size);
    return 0;
}

bool dds_matches(const uint8_t *buf, size_t len) {
    return len >= 8 && memcmp(buf, "DDS ", 4) == 0 && le32(buf + 4) == 124;
}

int dds_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "DirectDraw Surface");
    if (size >= 128) {
        uint32_t flags = le32(buf + 8);
        metadata_addf(out, "Height", "%u", le32(buf + 12));
        metadata_addf(out, "Width",  "%u", le32(buf + 16));
        if (flags & 0x800000) metadata_addf(out, "Depth",  "%u", le32(buf + 24));
        if (flags & 0x20000)  metadata_addf(out, "Mipmaps", "%u", le32(buf + 28));
        if (flags & 0x8)      metadata_addf(out, "Pitch",   "%u", le32(buf + 20));

        uint32_t pf_flags = le32(buf + 80);
        if (pf_flags & 0x4) {
            char cc[5] = {0};
            memcpy(cc, buf + 84, 4);
            metadata_add(out, "Pixel Format", cc);
        } else if (pf_flags & 0x40) {
            metadata_addf(out, "Pixel Format", "uncompressed RGB %u-bit", le32(buf + 88));
        }

        uint32_t caps2 = le32(buf + 112);
        if (caps2 & 0x200) metadata_add(out, "Texture Type", "cubemap");
    }

    file_io_munmap(buf, size);
    return 0;
}

bool ico_matches(const uint8_t *buf, size_t len) {
    if (len < 6) return false;
    if (buf[0] != 0 || buf[1] != 0) return false;
    if ((buf[2] != 1 && buf[2] != 2) || buf[3] != 0) return false;
    return le16(buf + 4) > 0;
}

int ico_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", buf[2] == 1 ? "Windows Icon" : "Windows Cursor");

    uint16_t count = le16(buf + 4);
    metadata_addf(out, "Image Count", "%u", count);

    for (uint16_t i = 0; i < count && i < 16; i++) {
        size_t e = 6 + (size_t)i * 16;
        if (e + 16 > size) break;
        unsigned w = buf[e]     ? buf[e]     : 256;
        unsigned h = buf[e + 1] ? buf[e + 1] : 256;
        char key[32];
        snprintf(key, sizeof(key), "Image %u", (unsigned)(i + 1));
        metadata_addf(out, key, "%ux%u, %u bpp, %u bytes",
                      w, h, le16(buf + e + 6), le32(buf + e + 8));
    }

    file_io_munmap(buf, size);
    return 0;
}

bool pcx_matches(const uint8_t *buf, size_t len) {
    if (len < 128) return false;
    if (buf[0] != 0x0A) return false;
    if (buf[1] > 5 || buf[1] == 1) return false;
    if (buf[2] != 1) return false;
    return buf[3] == 1 || buf[3] == 2 || buf[3] == 4 || buf[3] == 8;
}

int pcx_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    static const char *VERSION[] = {
        "2.5", NULL, "2.8 with palette", "2.8 without palette",
        "PC Paintbrush for Windows", "3.0",
    };

    metadata_add(out, "Format", "PCX");
    if (size >= 128) {
        if (VERSION[buf[1]]) metadata_add(out, "Version", VERSION[buf[1]]);
        metadata_addf(out, "Width",  "%u", le16(buf + 8)  - le16(buf + 4) + 1);
        metadata_addf(out, "Height", "%u", le16(buf + 10) - le16(buf + 6) + 1);
        metadata_addf(out, "Bit Depth",   "%u", buf[3]);
        metadata_addf(out, "Color Planes", "%u", buf[65]);
        metadata_addf(out, "X Resolution", "%u dpi", le16(buf + 12));
        metadata_addf(out, "Y Resolution", "%u dpi", le16(buf + 14));
        metadata_add (out, "Encoding", buf[2] == 1 ? "RLE" : "none");
    }

    file_io_munmap(buf, size);
    return 0;
}

bool hdr_matches(const uint8_t *buf, size_t len) {
    if (len >= 10 && memcmp(buf, "#?RADIANCE", 10) == 0) return true;
    if (len >= 6  && memcmp(buf, "#?RGBE", 6) == 0)      return true;
    return false;
}

static bool line_at(const uint8_t *buf, size_t size, size_t *off,
                    char *dst, size_t dstsz) {
    if (*off >= size) return false;
    size_t w = 0;
    while (*off < size && buf[*off] != '\n') {
        if (w + 1 < dstsz && buf[*off] >= 0x20 && buf[*off] < 0x7F) {
            dst[w++] = (char)buf[*off];
        }
        (*off)++;
    }
    (*off)++;
    dst[w] = 0;
    return true;
}

int hdr_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    metadata_add(out, "Format", "Radiance HDR");

    size_t off = 0;
    char line[256];
    int guard = 0;
    while (line_at(buf, size, &off, line, sizeof(line)) && guard++ < 64) {
        if (line[0] == 0) break;
        if      (strncmp(line, "FORMAT=",   7) == 0) metadata_add(out, "Pixel Format", line + 7);
        else if (strncmp(line, "EXPOSURE=", 9) == 0) metadata_add(out, "Exposure",     line + 9);
        else if (strncmp(line, "SOFTWARE=", 9) == 0) metadata_add(out, "Software",     line + 9);
        else if (strncmp(line, "GAMMA=",    6) == 0) metadata_add(out, "Gamma",        line + 6);
    }
    if (line_at(buf, size, &off, line, sizeof(line))) {
        int h = 0, w = 0;
        if (sscanf(line, "-Y %d +X %d", &h, &w) == 2) {
            metadata_addf(out, "Width",  "%d", w);
            metadata_addf(out, "Height", "%d", h);
        }
    }

    file_io_munmap(buf, size);
    return 0;
}

bool pnm_matches(const uint8_t *buf, size_t len) {
    if (len < 3) return false;
    if (buf[0] != 'P' || buf[1] < '1' || buf[1] > '6') return false;
    return buf[2] == ' ' || buf[2] == '\t' || buf[2] == '\n' || buf[2] == '\r';
}

static bool next_int(const uint8_t *buf, size_t size, size_t *off, long *val) {
    while (*off < size) {
        if (buf[*off] == '#') {
            while (*off < size && buf[*off] != '\n') (*off)++;
            continue;
        }
        if (buf[*off] > ' ') break;
        (*off)++;
    }
    if (*off >= size || buf[*off] < '0' || buf[*off] > '9') return false;
    long v = 0;
    while (*off < size && buf[*off] >= '0' && buf[*off] <= '9') {
        v = v * 10 + (buf[*off] - '0');
        (*off)++;
    }
    *val = v;
    return true;
}

int pnm_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    static const char *KIND[] = {
        "PBM (plain bitmap)", "PGM (plain greyscale)", "PPM (plain colour)",
        "PBM (binary bitmap)", "PGM (binary greyscale)", "PPM (binary colour)",
    };

    metadata_add(out, "Format", "Netpbm");
    metadata_add(out, "Subtype", KIND[buf[1] - '1']);

    size_t off = 2;
    long w = 0, h = 0, maxval = 0;
    if (next_int(buf, size, &off, &w)) metadata_addf(out, "Width",  "%ld", w);
    if (next_int(buf, size, &off, &h)) metadata_addf(out, "Height", "%ld", h);
    if (buf[1] != '1' && buf[1] != '4' && next_int(buf, size, &off, &maxval)) {
        metadata_addf(out, "Max Value", "%ld", maxval);
        metadata_addf(out, "Bit Depth", "%d", maxval > 255 ? 16 : 8);
    }

    file_io_munmap(buf, size);
    return 0;
}
