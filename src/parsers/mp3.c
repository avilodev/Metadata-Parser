#include "parsers/mp3.h"

#include <string.h>

#include "file_io.h"
#include "parsers/id3.h"

bool mp3_matches(const uint8_t *buf, size_t len) {
    if (len >= 3 && buf[0] == 'I' && buf[1] == 'D' && buf[2] == '3') return true;
    if (len >= 2 && buf[0] == 0xFF && (buf[1] & 0xE0) == 0xE0)       return true;
    return false;
}

static void parse_mpeg_frame(const uint8_t *buf, size_t size, size_t start, MetadataList *out) {
    static const int BITRATES[2][3][16] = {
        {
            {0,32,64,96,128,160,192,224,256,288,320,352,384,416,448,0},
            {0,32,48,56,64,80,96,112,128,160,192,224,256,320,384,0},
            {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0},
        },
        {
            {0,32,48,56,64,80,96,112,128,144,160,176,192,224,256,0},
            {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0},
            {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0},
        },
    };
    static const int SAMPLE_RATES[3][3] = {
        {44100,48000,32000},
        {22050,24000,16000},
        {11025,12000,8000},
    };
    static const char *CHANNEL_MODES[] = {"Stereo","Joint stereo","Dual channel","Mono"};

    for (size_t i = start; i + 4 <= size; i++) {
        if (buf[i] != 0xFF || (buf[i+1] & 0xE0) != 0xE0) continue;

        uint8_t h1 = buf[i+1], h2 = buf[i+2], h3 = buf[i+3];
        int ver_id  = (h1 >> 3) & 0x3;
        int layer   = 3 - ((h1 >> 1) & 0x3);
        int br_idx  = (h2 >> 4) & 0xF;
        int sr_idx  = (h2 >> 2) & 0x3;
        int ch_mode = (h3 >> 6) & 0x3;

        if (ver_id == 1 || layer > 2 || br_idx == 0 || br_idx == 15
                        || sr_idx == 3) continue;

        int mpeg_v = (ver_id == 3) ? 0 : 1;
        int sr_v   = (ver_id == 3) ? 0 : (ver_id == 2) ? 1 : 2;

        const char *ver_str = (ver_id == 3) ? "MPEG 1"
                            : (ver_id == 2) ? "MPEG 2"
                            : "MPEG 2.5";
        const char *layer_str = layer == 0 ? "Layer I"
                              : layer == 1 ? "Layer II" : "Layer III";

        metadata_add (out, "MPEG Version",  ver_str);
        metadata_add (out, "MPEG Layer",    layer_str);
        metadata_addf(out, "Bitrate",       "%d kbps", BITRATES[mpeg_v][layer][br_idx]);
        metadata_addf(out, "Sample Rate",   "%d Hz",   SAMPLE_RATES[sr_v][sr_idx]);
        metadata_add (out, "Channel Mode",  CHANNEL_MODES[ch_mode]);
        metadata_add (out, "VBR",           (h2 & 0x2) ? "yes (padded)" : "no");
        break;
    }
}

int mp3_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    metadata_add (out, "Format",    "MP3");
    metadata_addf(out, "File Size", "%zu bytes", size);

    size_t id3v2_end = 0;

    if (size >= 10 && buf[0] == 'I' && buf[1] == 'D' && buf[2] == '3') {
        uint32_t tag_size = id3_synchsafe(buf + 6);
        id3v2_end = 10 + (size_t)tag_size;
        if (id3v2_end > size) id3v2_end = size;
        id3v2_parse(buf, id3v2_end, out);
    }

    if (size >= 128) {
        const uint8_t *v1 = buf + size - 128;
        if (v1[0] == 'T' && v1[1] == 'A' && v1[2] == 'G')
            id3v1_parse(v1, out);
    }

    parse_mpeg_frame(buf, size, id3v2_end, out);

    file_io_munmap(buf, size);
    return 0;
}
