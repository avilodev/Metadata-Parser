#include "parsers/png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "file_io.h"
#include "parsers/exif.h"

static const uint8_t PNG_SIG[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] <<  8) |
           ((uint32_t)p[3]);
}

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

bool png_matches(const uint8_t *buf, size_t len) {
    return len >= sizeof(PNG_SIG) && memcmp(buf, PNG_SIG, sizeof(PNG_SIG)) == 0;
}

static const char *color_type_str(uint8_t ct) {
    switch (ct) {
        case 0: return "Grayscale";
        case 2: return "RGB";
        case 3: return "Palette";
        case 4: return "Grayscale + Alpha";
        case 6: return "RGB + Alpha";
        default: return "Unknown";
    }
}

static const char *interlace_str(uint8_t i) {
    return i == 0 ? "None" : i == 1 ? "Adam7" : "Unknown";
}

static void handle_ihdr(const uint8_t *data, uint32_t len, MetadataList *out) {
    if (len < 13) return;
    metadata_addf(out, "Width",              "%u", be32(data));
    metadata_addf(out, "Height",             "%u", be32(data + 4));
    metadata_addf(out, "Bit Depth",          "%u", data[8]);
    metadata_add (out, "Color Type",         color_type_str(data[9]));
    metadata_addf(out, "Compression Method", "%u", data[10]);
    metadata_addf(out, "Filter Method",      "%u", data[11]);
    metadata_add (out, "Interlace Method",   interlace_str(data[12]));
}

static void handle_text(const uint8_t *data, uint32_t len, MetadataList *out) {
    size_t klen = 0;
    while (klen < len && data[klen] != 0) klen++;
    if (klen >= len) return;

    char key[96];
    snprintf(key, sizeof(key), "tEXt:%.*s", (int)klen, (const char *)data);

    uint32_t tlen = len - (uint32_t)klen - 1;
    char *val = strndup((const char *)data + klen + 1, tlen);
    metadata_add(out, key, val ? val : "");
    free(val);
}

static void handle_phys(const uint8_t *data, uint32_t len, MetadataList *out) {
    if (len < 9) return;
    metadata_addf(out, "Pixels/Unit X", "%u", be32(data));
    metadata_addf(out, "Pixels/Unit Y", "%u", be32(data + 4));
    metadata_add (out, "Phys Unit",     data[8] == 1 ? "meters" : "unknown");
}

static void handle_time(const uint8_t *data, uint32_t len, MetadataList *out) {
    if (len < 7) return;
    metadata_addf(out, "Last Modified",
                  "%04u-%02u-%02u %02u:%02u:%02u",
                  be16(data), data[2], data[3], data[4], data[5], data[6]);
}

static void handle_gama(const uint8_t *data, uint32_t len, MetadataList *out) {
    if (len < 4) return;
    metadata_addf(out, "Gamma", "%.5f", (double)be32(data) / 100000.0);
}

static void handle_srgb(const uint8_t *data, uint32_t len, MetadataList *out) {
    if (len < 1) return;
    const char *intent = "Unknown";
    switch (data[0]) {
        case 0: intent = "Perceptual";            break;
        case 1: intent = "Relative colorimetric"; break;
        case 2: intent = "Saturation";            break;
        case 3: intent = "Absolute colorimetric"; break;
    }
    metadata_add(out, "sRGB Rendering Intent", intent);
}

int png_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 8 || !png_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "PNG");
    metadata_addf(out, "File Size", "%zu bytes", size);

    size_t off = 8;
    while (off + 12 <= size) {
        uint32_t clen = be32(buf + off);
        if (clen > size - off - 12) break;

        char type[5] = {0};
        memcpy(type, buf + off + 4, 4);
        const uint8_t *cdata = buf + off + 8;

        if      (memcmp(type, "IHDR", 4) == 0) handle_ihdr(cdata, clen, out);
        else if (memcmp(type, "tEXt", 4) == 0) handle_text(cdata, clen, out);
        else if (memcmp(type, "pHYs", 4) == 0) handle_phys(cdata, clen, out);
        else if (memcmp(type, "tIME", 4) == 0) handle_time(cdata, clen, out);
        else if (memcmp(type, "gAMA", 4) == 0) handle_gama(cdata, clen, out);
        else if (memcmp(type, "sRGB", 4) == 0) handle_srgb(cdata, clen, out);
        else if (memcmp(type, "eXIf", 4) == 0) exif_parse_tiff(cdata, clen, out);
        else if (memcmp(type, "IEND", 4) == 0) break;
        /* TODO: iTXt (international text, optional compression)
         *       zTXt (compressed text — needs zlib)
         *       cHRM (primary chromaticities)
         *       bKGD (background color)
         *       sBIT (significant bits)
         *       hIST (palette histogram)
         *       PLTE (palette) */

        off += 12 + clen;
    }

    file_io_munmap(buf, size);
    return 0;
}
