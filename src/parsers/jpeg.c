#include "parsers/jpeg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "byteorder.h"
#include "file_io.h"
#include "parsers/exif.h"
#include "parsers/icc.h"
#include "parsers/iptc.h"
#include "parsers/xmp.h"

bool jpeg_matches(const uint8_t *buf, size_t len) {
    return len >= 3 && buf[0] == 0xFF && buf[1] == 0xD8 && buf[2] == 0xFF;
}

static const char *sof_mode(uint8_t marker) {
    switch (marker) {
        case 0xC0: return "Baseline DCT";
        case 0xC1: return "Extended Sequential DCT";
        case 0xC2: return "Progressive DCT";
        case 0xC3: return "Lossless";
        case 0xC5: return "Differential Sequential DCT";
        case 0xC6: return "Differential Progressive DCT";
        case 0xC7: return "Differential Lossless";
        case 0xC9: return "Extended Sequential DCT, Arithmetic";
        case 0xCA: return "Progressive DCT, Arithmetic";
        case 0xCB: return "Lossless, Arithmetic";
        default:   return "Unknown";
    }
}

static void handle_sof(uint8_t marker,
                       const uint8_t *seg, uint16_t slen,
                       MetadataList *out) {
    if (slen < 8) return;
    metadata_add (out, "Encoding",   sof_mode(marker));
    metadata_addf(out, "Bit Depth",  "%u", seg[2]);
    metadata_addf(out, "Height",     "%u", be16(seg + 3));
    metadata_addf(out, "Width",      "%u", be16(seg + 5));
    metadata_addf(out, "Components", "%u", seg[7]);
}

static void handle_app0(const uint8_t *seg, uint16_t slen, MetadataList *out) {
    if (slen < 2 + 5) return;
    const uint8_t *p = seg + 2;
    if (memcmp(p, "JFIF", 4) != 0) return;

    metadata_add(out, "APP0 Identifier", "JFIF");
    if (slen < 2 + 14) return;

    uint8_t  v_maj = p[5];
    uint8_t  v_min = p[6];
    uint8_t  units = p[7];
    uint16_t xd    = be16(p + 8);
    uint16_t yd    = be16(p + 10);

    const char *unit_str = units == 0 ? "none (aspect ratio)" :
                           units == 1 ? "dpi"                 :
                           units == 2 ? "dpcm"                : "unknown";

    metadata_addf(out, "JFIF Version", "%u.%02u", v_maj, v_min);
    metadata_add (out, "Density Unit", unit_str);
    metadata_addf(out, "X Density",    "%u", xd);
    metadata_addf(out, "Y Density",    "%u", yd);
}

static void handle_comment(const uint8_t *seg, uint16_t slen, MetadataList *out) {
    if (slen <= 2) return;
    char *cmt = strndup((const char *)(seg + 2), slen - 2);
    metadata_add(out, "Comment", cmt ? cmt : "");
    free(cmt);
}

static void handle_app1(const uint8_t *seg, uint16_t slen, MetadataList *out) {
    if (slen < 2 + 6) return;
    const uint8_t *p = seg + 2;
    size_t         plen = (size_t)slen - 2;

    if (plen >= 6 && memcmp(p, "Exif\0\0", 6) == 0) {
        exif_parse_tiff(p + 6, plen - 6, out);
        return;
    }

    static const char XMP_ID[] = "http://ns.adobe.com/xap/1.0/";
    size_t xmp_id_len = sizeof(XMP_ID);
    if (plen >= xmp_id_len && memcmp(p, XMP_ID, xmp_id_len) == 0) {
        xmp_parse(p + xmp_id_len, plen - xmp_id_len, out);
        return;
    }

    metadata_add(out, "APP1", "present (unknown identifier)");
}

static void handle_app2(const uint8_t *seg, uint16_t slen, MetadataList *out) {
    static const char ICC_ID[] = "ICC_PROFILE";
    if (slen < 2 + sizeof(ICC_ID) + 2) {
        metadata_add(out, "APP2", "present");
        return;
    }
    const uint8_t *p = seg + 2;
    size_t plen = (size_t)slen - 2;
    if (memcmp(p, ICC_ID, sizeof(ICC_ID)) != 0) {
        metadata_add(out, "APP2", "present");
        return;
    }
    size_t off = sizeof(ICC_ID) + 2;
    metadata_addf(out, "ICC Chunk", "%u of %u", p[sizeof(ICC_ID)], p[sizeof(ICC_ID) + 1]);
    if (plen > off) icc_parse(p + off, plen - off, out);
}

static void handle_app13(const uint8_t *seg, uint16_t slen, MetadataList *out) {
    static const char PS_ID[] = "Photoshop 3.0";
    if (slen < 2 + sizeof(PS_ID)) {
        metadata_add(out, "APP13", "present");
        return;
    }
    const uint8_t *p = seg + 2;
    size_t plen = (size_t)slen - 2;
    if (memcmp(p, PS_ID, sizeof(PS_ID)) != 0) {
        metadata_add(out, "APP13", "present");
        return;
    }
    iptc_parse_irb(p + sizeof(PS_ID), plen - sizeof(PS_ID), out);
}

int jpeg_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (!jpeg_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "JPEG");
    metadata_addf(out, "File Size", "%zu bytes", size);

    size_t off = 2;
    while (off + 4 <= size) {
        if (buf[off] != 0xFF) break;
        while (off < size && buf[off] == 0xFF) off++;
        if (off >= size) break;

        uint8_t marker = buf[off++];

        if (marker == 0xD9) break;
        if (marker == 0xDA) break;
        if (marker == 0x00) continue;
        if (marker == 0x01) continue;
        if (marker >= 0xD0 && marker <= 0xD7) continue;

        if (off + 2 > size) break;
        uint16_t slen = be16(buf + off);
        if (slen < 2 || off + slen > size) break;

        const uint8_t *seg = buf + off;

        if (marker >= 0xC0 && marker <= 0xCF &&
            marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
            handle_sof(marker, seg, slen, out);
        } else if (marker == 0xE0) {
            handle_app0(seg, slen, out);
        } else if (marker == 0xE1) {
            handle_app1(seg, slen, out);
        } else if (marker == 0xE2) {
            handle_app2(seg, slen, out);
        } else if (marker == 0xED) {
            handle_app13(seg, slen, out);
        } else if (marker == 0xEE) {
            metadata_add(out, "APP14 (Adobe)", "present");
        } else if (marker == 0xFE) {
            handle_comment(seg, slen, out);
        }

        off += slen;
    }

    file_io_munmap(buf, size);
    return 0;
}
