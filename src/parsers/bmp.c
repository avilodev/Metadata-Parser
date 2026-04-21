#include "parsers/bmp.h"

#include <string.h>

#include "file_io.h"

static uint16_t le16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool bmp_matches(const uint8_t *buf, size_t len) {
    return len >= 2 && buf[0] == 'B' && buf[1] == 'M';
}

static const char *compression_str(uint32_t c) {
    switch (c) {
        case 0:  return "BI_RGB (none)";
        case 1:  return "BI_RLE8";
        case 2:  return "BI_RLE4";
        case 3:  return "BI_BITFIELDS";
        case 4:  return "BI_JPEG";
        case 5:  return "BI_PNG";
        case 6:  return "BI_ALPHABITFIELDS";
        case 11: return "BI_CMYK";
        case 12: return "BI_CMYKRLE8";
        case 13: return "BI_CMYKRLE4";
    }
    return "unknown";
}

static const char *dib_header_name(uint32_t size) {
    switch (size) {
        case 12:  return "BITMAPCOREHEADER (OS/2 v1)";
        case 40:  return "BITMAPINFOHEADER";
        case 52:  return "BITMAPV2INFOHEADER";
        case 56:  return "BITMAPV3INFOHEADER";
        case 64:  return "BITMAPINFOHEADER (OS/2 v2)";
        case 108: return "BITMAPV4HEADER";
        case 124: return "BITMAPV5HEADER";
    }
    return "unknown";
}

int bmp_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 54 || !bmp_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "BMP");
    metadata_addf(out, "File Size", "%zu bytes", size);

    uint32_t file_size  = le32(buf + 2);
    uint32_t px_offset  = le32(buf + 10);
    uint32_t dib_size   = le32(buf + 14);

    metadata_addf(out, "Declared File Size", "%u bytes", file_size);
    metadata_addf(out, "Pixel Data Offset",  "%u bytes", px_offset);
    metadata_add (out, "DIB Header Type",    dib_header_name(dib_size));

    if (14 + dib_size > size) {
        file_io_munmap(buf, size);
        return 0;
    }

    const uint8_t *dib = buf + 14;

    if (dib_size == 12) {
        /* BITMAPCOREHEADER */
        int32_t w = (int32_t)(uint32_t)le16(dib + 4);
        int32_t h = (int32_t)(uint32_t)le16(dib + 6);
        metadata_addf(out, "Width",     "%d px", w);
        metadata_addf(out, "Height",    "%d px", h);
        metadata_addf(out, "Bit Count", "%u", le16(dib + 10));
    } else if (dib_size >= 40) {
        int32_t  w          = (int32_t)le32(dib + 4);
        int32_t  h          = (int32_t)le32(dib + 8);
        uint16_t bit_count  = le16(dib + 14);
        uint32_t compression= le32(dib + 16);
        uint32_t img_size   = le32(dib + 20);
        int32_t  xppm       = (int32_t)le32(dib + 24);
        int32_t  yppm       = (int32_t)le32(dib + 28);
        uint32_t clr_used   = le32(dib + 32);

        metadata_addf(out, "Width",         "%d px", w < 0 ? -w : w);
        metadata_addf(out, "Height",        "%d px", h < 0 ? -h : h);
        metadata_add (out, "Row Order",     h < 0  ? "top-down" : "bottom-up");
        metadata_addf(out, "Bit Depth",     "%u bpp", bit_count);
        metadata_add (out, "Compression",   compression_str(compression));
        if (img_size > 0)
            metadata_addf(out, "Image Data Size", "%u bytes", img_size);
        if (xppm > 0) metadata_addf(out, "X Resolution", "%d px/m (%.0f dpi)", xppm, xppm * 0.0254);
        if (yppm > 0) metadata_addf(out, "Y Resolution", "%d px/m (%.0f dpi)", yppm, yppm * 0.0254);
        if (clr_used > 0)
            metadata_addf(out, "Colors Used", "%u", clr_used);
        if (dib_size >= 108) {
            /* BITMAPV4HEADER — color space and gamma */
            uint32_t cs_type = le32(dib + 36);
            if (cs_type == 0x73524742) metadata_add(out, "Color Space", "sRGB");
            else if (cs_type == 0x57696E20) metadata_add(out, "Color Space", "Windows default");
            else if (cs_type == 0) metadata_add(out, "Color Space", "calibrated RGB (endpoints stored)");
            else metadata_addf(out, "Color Space Type", "0x%08x", cs_type);
        }
        if (dib_size >= 124) {
            uint32_t intent = le32(dib + 108);
            const char *ri = intent == 1 ? "Saturation"
                           : intent == 2 ? "Relative colorimetric"
                           : intent == 4 ? "Perceptual"
                           : intent == 8 ? "Absolute colorimetric" : "unknown";
            metadata_add(out, "Rendering Intent", ri);
        }
    }

    file_io_munmap(buf, size);
    return 0;
}
