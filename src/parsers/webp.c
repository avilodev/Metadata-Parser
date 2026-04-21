#include "parsers/webp.h"

#include <string.h>

#include "file_io.h"
#include "parsers/exif.h"

bool webp_matches(const uint8_t *buf, size_t len) {
    return len >= 12 && buf[0] == 'R' && buf[1] == 'I' && buf[2] == 'F' && buf[3] == 'F'
                     && buf[8] == 'W' && buf[9] == 'E' && buf[10] == 'B' && buf[11] == 'P';
}

static uint16_t le16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int webp_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 12 || !webp_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "WebP");
    metadata_addf(out, "File Size", "%zu bytes", size);

    uint32_t riff_size = le32(buf + 4);
    metadata_addf(out, "RIFF Chunk Size", "%u bytes", riff_size);

    /* Walk chunks starting after RIFF header (12 bytes) */
    size_t off = 12;
    bool got_vp8x = false;

    while (off + 8 <= size) {
        char type[5] = {0};
        memcpy(type, buf + off, 4);
        uint32_t csize = le32(buf + off + 4);
        off += 8;

        if (off + csize > size) break;
        const uint8_t *cdata = buf + off;

        if (memcmp(type, "VP8 ", 4) == 0) {
            metadata_add(out, "Codec", "VP8 (lossy)");
            /* VP8 bitstream: first 3 bytes = frame tag, then start code 0x9D 0x01 0x2A */
            if (csize >= 10 && cdata[3] == 0x9D && cdata[4] == 0x01 && cdata[5] == 0x2A) {
                uint16_t wp = le16(cdata + 6);
                uint16_t hp = le16(cdata + 8);
                metadata_addf(out, "Width",  "%u px", wp & 0x3FFF);
                metadata_addf(out, "Height", "%u px", hp & 0x3FFF);
                const char *hscale = ((wp >> 14) == 0) ? "none"
                                   : ((wp >> 14) == 1) ? "5/4"
                                   : ((wp >> 14) == 2) ? "5/3" : "2";
                const char *vscale = ((hp >> 14) == 0) ? "none"
                                   : ((hp >> 14) == 1) ? "5/4"
                                   : ((hp >> 14) == 2) ? "5/3" : "2";
                if ((wp >> 14) != 0) metadata_add(out, "H Scale", hscale);
                if ((hp >> 14) != 0) metadata_add(out, "V Scale", vscale);
            }
        } else if (memcmp(type, "VP8L", 4) == 0) {
            metadata_add(out, "Codec", "VP8L (lossless)");
            /* VP8L: signature 0x2F, then 28-bit packed (14-bit width-1, 14-bit height-1) */
            if (csize >= 5 && cdata[0] == 0x2F) {
                uint32_t bits = (uint32_t)cdata[1]
                             | ((uint32_t)cdata[2] << 8)
                             | ((uint32_t)cdata[3] << 16)
                             | ((uint32_t)cdata[4] << 24);
                uint32_t w = (bits & 0x3FFF) + 1;
                uint32_t h = ((bits >> 14) & 0x3FFF) + 1;
                metadata_addf(out, "Width",  "%u px", w);
                metadata_addf(out, "Height", "%u px", h);
                bool has_alpha = (bits >> 28) & 1;
                metadata_add(out, "Alpha", has_alpha ? "yes" : "no");
            }
        } else if (memcmp(type, "VP8X", 4) == 0 && csize >= 10) {
            got_vp8x = true;
            metadata_add(out, "Codec", "VP8X (extended)");
            uint8_t flags = cdata[0];
            metadata_add(out, "ICC Profile", (flags >> 5) & 1 ? "yes" : "no");
            metadata_add(out, "Alpha",       (flags >> 4) & 1 ? "yes" : "no");
            metadata_add(out, "EXIF",        (flags >> 3) & 1 ? "yes" : "no");
            metadata_add(out, "XMP",         (flags >> 2) & 1 ? "yes" : "no");
            metadata_add(out, "Animation",   (flags >> 1) & 1 ? "yes" : "no");
            /* Canvas width/height stored as (value - 1) in 3 bytes LE */
            uint32_t w = ((uint32_t)cdata[4] | ((uint32_t)cdata[5] << 8)
                                              | ((uint32_t)cdata[6] << 16)) + 1;
            uint32_t h = ((uint32_t)cdata[7] | ((uint32_t)cdata[8] << 8)
                                              | ((uint32_t)cdata[9] << 16)) + 1;
            metadata_addf(out, "Canvas Width",  "%u px", w);
            metadata_addf(out, "Canvas Height", "%u px", h);
        } else if (memcmp(type, "ANIM", 4) == 0 && csize >= 6) {
            uint16_t loop = le16(cdata + 4);
            metadata_addf(out, "Animation Loop Count",
                          loop == 0 ? "infinite" : "%u", loop);
        } else if (memcmp(type, "ANMF", 4) == 0 && csize >= 24) {
            /* TODO: count animation frames */
            (void)got_vp8x;
        } else if (memcmp(type, "EXIF", 4) == 0) {
            exif_parse_tiff(cdata, csize, out);
        } else if (memcmp(type, "XMP ", 4) == 0) {
            metadata_addf(out, "XMP", "present (%u bytes — TODO RDF/XML parse)", csize);
        } else if (memcmp(type, "ICCP", 4) == 0) {
            metadata_addf(out, "ICC Profile", "present (%u bytes)", csize);
        }

        off += csize + (csize & 1); /* chunks are word-aligned */
    }

    file_io_munmap(buf, size);
    return 0;
}
