#include "parsers/flac.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "file_io.h"

bool flac_matches(const uint8_t *buf, size_t len) {
    return len >= 4 && buf[0] == 'f' && buf[1] == 'L'
                    && buf[2] == 'a' && buf[3] == 'C';
}

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static uint32_t be24(const uint8_t *p) {
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void parse_streaminfo(const uint8_t *d, uint32_t len, MetadataList *out) {
    if (len < 34) return;

    metadata_addf(out, "Min Block Size", "%u samples", be16(d));
    metadata_addf(out, "Max Block Size", "%u samples", be16(d + 2));
    metadata_addf(out, "Min Frame Size", "%u bytes",   be24(d + 4));
    metadata_addf(out, "Max Frame Size", "%u bytes",   be24(d + 7));

    /* 64-bit packed field at d[10..17]:
     * bits 63-44: sample_rate (20 bits)
     * bits 43-41: channels - 1 (3 bits)
     * bits 40-36: bits_per_sample - 1 (5 bits)
     * bits 35-0:  total_samples (36 bits) */
    uint64_t packed = 0;
    for (int i = 0; i < 8; i++) packed = (packed << 8) | d[10 + i];

    uint32_t sample_rate   = (uint32_t)((packed >> 44) & 0xFFFFF);
    uint8_t  channels      = (uint8_t)(((packed >> 41) & 0x7) + 1);
    uint8_t  bps           = (uint8_t)(((packed >> 36) & 0x1F) + 1);
    uint64_t total_samples = packed & 0xFFFFFFFFFULL;

    metadata_addf(out, "Sample Rate",    "%u Hz", sample_rate);
    metadata_addf(out, "Channels",       "%u", channels);
    metadata_addf(out, "Bits per Sample","%u", bps);
    metadata_addf(out, "Total Samples",  "%" PRIu64, total_samples);

    if (sample_rate > 0 && total_samples > 0) {
        double dur = (double)total_samples / sample_rate;
        uint32_t h  = (uint32_t)(dur / 3600);
        uint32_t m  = (uint32_t)((dur - h * 3600) / 60);
        double   s  = dur - h * 3600 - m * 60;
        if (h > 0) metadata_addf(out, "Duration", "%uh %um %.2fs (%.2f sec total)", h, m, s, dur);
        else       metadata_addf(out, "Duration", "%um %.2fs (%.2f sec total)", m, s, dur);
    }

    /* MD5 of decoded audio */
    const uint8_t *md5 = d + 18;
    bool all_zero = true;
    for (int i = 0; i < 16; i++) if (md5[i]) { all_zero = false; break; }
    if (!all_zero) {
        char md5str[33];
        for (int i = 0; i < 16; i++) snprintf(md5str + i * 2, 3, "%02x", md5[i]);
        metadata_add(out, "Audio MD5", md5str);
    }
}

static void parse_vorbis_comment(const uint8_t *d, uint32_t len, MetadataList *out) {
    if (len < 4) return;

    uint32_t vlen = le32(d);
    if (4 + vlen > len) return;

    char vendor[256] = {0};
    size_t vcopy = vlen < sizeof(vendor) - 1 ? vlen : sizeof(vendor) - 1;
    memcpy(vendor, d + 4, vcopy);
    metadata_add(out, "Encoder", vendor);

    uint32_t off = 4 + vlen;
    if (off + 4 > len) return;
    uint32_t count = le32(d + off);
    off += 4;

    for (uint32_t i = 0; i < count && off + 4 <= len; i++) {
        uint32_t clen = le32(d + off);
        off += 4;
        if (off + clen > len) break;

        /* Split "KEY=value" */
        const char *entry = (const char *)(d + off);
        uint32_t    elen  = clen;
        size_t      eq    = 0;
        while (eq < elen && entry[eq] != '=') eq++;

        if (eq < elen) {
            char key[128] = {0};
            size_t klen = eq < sizeof(key) - 1 ? eq : sizeof(key) - 1;
            memcpy(key, entry, klen);
            /* Capitalise first letter, lowercase rest for readability */
            for (size_t j = 0; j < klen; j++) {
                key[j] = (j == 0) ? (char)(key[j] >= 'a' && key[j] <= 'z'
                                    ? key[j] - 32 : key[j])
                                  : (char)(key[j] >= 'A' && key[j] <= 'Z'
                                    ? key[j] + 32 : key[j]);
            }
            char *val = strndup(entry + eq + 1, elen - eq - 1);
            metadata_add(out, key, val ? val : "");
            free(val);
        }
        off += clen;
    }
}

int flac_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (!flac_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "FLAC");
    metadata_addf(out, "File Size", "%zu bytes", size);

    size_t off = 4;
    while (off + 4 <= size) {
        uint8_t  header    = buf[off];
        bool     last      = (header >> 7) & 1;
        uint8_t  block_type= header & 0x7F;
        uint32_t block_len = be24(buf + off + 1);
        off += 4;

        if (off + block_len > size) break;

        switch (block_type) {
            case 0: parse_streaminfo    (buf + off, block_len, out); break;
            case 4: parse_vorbis_comment(buf + off, block_len, out); break;
            /* TODO: block type 6 = PICTURE (album art dimensions, MIME type, description)
             *       block type 3 = SEEKTABLE
             *       block type 5 = CUESHEET */
        }

        off += block_len;
        if (last) break;
    }

    file_io_munmap(buf, size);
    return 0;
}
