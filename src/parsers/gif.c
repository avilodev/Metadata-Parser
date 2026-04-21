#include "parsers/gif.h"

#include <string.h>

#include "file_io.h"

bool gif_matches(const uint8_t *buf, size_t len) {
    return len >= 6 && buf[0] == 'G' && buf[1] == 'I' && buf[2] == 'F'
        && (memcmp(buf, "GIF87a", 6) == 0 || memcmp(buf, "GIF89a", 6) == 0);
}

static uint16_t le16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static size_t skip_sub_blocks(const uint8_t *buf, size_t size, size_t off) {
    while (off < size) {
        uint8_t block_size = buf[off++];
        if (block_size == 0) break;
        off += block_size;
    }
    return off;
}

int gif_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 13 || !gif_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "GIF");
    metadata_addf(out, "File Size", "%zu bytes", size);

    char ver[7] = {0};
    memcpy(ver, buf, 6);
    metadata_add (out, "Version",        ver);
    metadata_addf(out, "Canvas Width",   "%u px", le16(buf + 6));
    metadata_addf(out, "Canvas Height",  "%u px", le16(buf + 8));

    uint8_t packed        = buf[10];
    bool    has_gct       = (packed >> 7) & 1;
    uint8_t color_res     = ((packed >> 4) & 0x7) + 1;
    uint8_t gct_size_flag = packed & 0x7;
    uint32_t gct_colors   = 1u << (gct_size_flag + 1);

    metadata_addf(out, "Color Resolution", "%u bits", color_res);
    if (has_gct) {
        metadata_add (out, "Global Color Table", "yes");
        metadata_addf(out, "Global Palette Size", "%u colors", gct_colors);
    } else {
        metadata_add (out, "Global Color Table", "no");
    }
    metadata_addf(out, "Background Color Index", "%u", buf[11]);

    uint32_t loop_count  = 0;
    bool     has_loop    = false;
    uint32_t frame_count = 0;
    uint32_t min_delay   = UINT32_MAX;
    uint32_t max_delay   = 0;
    char     comment[512] = {0};
    size_t   comment_len  = 0;

    size_t off = 13;
    if (has_gct) off += (size_t)gct_colors * 3;

    while (off < size) {
        uint8_t introducer = buf[off++];

        if (introducer == 0x3B) break; /* Trailer */

        if (introducer == 0x2C) {
            /* Image descriptor */
            frame_count++;
            if (off + 9 > size) break;
            uint8_t local_packed = buf[off + 8];
            bool    has_lct      = (local_packed >> 7) & 1;
            uint8_t lct_flag     = local_packed & 0x7;
            off += 9;
            if (has_lct) off += (size_t)(1u << (lct_flag + 1)) * 3;
            if (off >= size) break;
            off++;                          /* LZW minimum code size */
            off = skip_sub_blocks(buf, size, off);
            continue;
        }

        if (introducer == 0x21) {
            /* Extension */
            if (off >= size) break;
            uint8_t label = buf[off++];

            if (label == 0xF9 && off + 2 < size) {
                /* Graphic Control Extension */
                uint8_t block_sz = buf[off++];
                if (block_sz >= 4 && off + 4 <= size) {
                    uint16_t delay = le16(buf + off + 1); /* 1/100 sec */
                    if (delay < min_delay) min_delay = delay;
                    if (delay > max_delay) max_delay = delay;
                    off += block_sz;
                    if (off < size && buf[off] == 0) off++;
                } else {
                    off = skip_sub_blocks(buf, size, off);
                }
                continue;
            }

            if (label == 0xFE) {
                /* Comment Extension */
                size_t start = off;
                off = skip_sub_blocks(buf, size, off);
                /* Collect comment text from sub-blocks */
                size_t pos = start;
                while (pos < off && comment_len + 1 < sizeof(comment)) {
                    uint8_t bsz = buf[pos++];
                    if (bsz == 0) break;
                    size_t copy = bsz;
                    if (comment_len + copy >= sizeof(comment))
                        copy = sizeof(comment) - comment_len - 1;
                    memcpy(comment + comment_len, buf + pos, copy);
                    comment_len += copy;
                    pos += bsz;
                }
                continue;
            }

            if (label == 0xFF && off + 12 <= size) {
                /* Application Extension */
                uint8_t block_sz = buf[off++];
                if (block_sz == 11 && off + 11 <= size) {
                    if (memcmp(buf + off, "NETSCAPE2.0", 11) == 0) {
                        off += 11;
                        if (off + 4 <= size && buf[off] == 3 && buf[off + 1] == 1) {
                            loop_count = le16(buf + off + 2);
                            has_loop   = true;
                        }
                    } else {
                        off += 11;
                    }
                } else {
                    off += block_sz;
                }
                off = skip_sub_blocks(buf, size, off);
                continue;
            }

            off = skip_sub_blocks(buf, size, off);
            continue;
        }

        break;
    }

    metadata_addf(out, "Frame Count", "%u", frame_count);
    if (frame_count > 1) {
        metadata_add(out, "Animated", "yes");
        if (has_loop) {
            if (loop_count == 0) metadata_add(out, "Loop Count", "infinite");
            else                 metadata_addf(out, "Loop Count", "%u", loop_count);
        }
        if (min_delay != UINT32_MAX) {
            metadata_addf(out, "Min Frame Delay", "%u ms", min_delay * 10);
            metadata_addf(out, "Max Frame Delay", "%u ms", max_delay * 10);
        }
    }
    if (comment_len > 0) {
        comment[comment_len] = 0;
        metadata_add(out, "Comment", comment);
    }

    file_io_munmap(buf, size);
    return 0;
}
