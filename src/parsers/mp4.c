#include "parsers/mp4.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "file_io.h"

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8)  |  (uint32_t)p[3];
}
static uint64_t be64(const uint8_t *p) {
    return ((uint64_t)be32(p) << 32) | be32(p + 4);
}

/* Mac/QuickTime epoch: Jan 1 1904. Unix epoch: Jan 1 1970.
 * Difference: 66 years = 2082844800 seconds. */
#define MAC_EPOCH_DELTA 2082844800ULL

static void fmt_mac_time(uint64_t mac_ts, char *buf, size_t n) {
    if (mac_ts < MAC_EPOCH_DELTA) { snprintf(buf, n, "n/a"); return; }
    time_t   unix_ts = (time_t)(mac_ts - MAC_EPOCH_DELTA);
    struct tm tm_val;
    gmtime_r(&unix_ts, &tm_val);
    strftime(buf, n, "%Y-%m-%d %H:%M:%S UTC", &tm_val);
}

static void fmt_duration(uint64_t ticks, uint32_t timescale, char *buf, size_t n) {
    if (timescale == 0) { snprintf(buf, n, "unknown"); return; }
    double sec = (double)ticks / timescale;
    uint32_t h = (uint32_t)(sec / 3600);
    uint32_t m = (uint32_t)((sec - h * 3600) / 60);
    double   s = sec - h * 3600 - m * 60;
    if (h > 0) snprintf(buf, n, "%uh %um %.2fs", h, m, s);
    else       snprintf(buf, n, "%um %.2fs (%.2f sec)", m, s, sec);
}

bool mp4_matches(const uint8_t *buf, size_t len) {
    if (len < 12) return false;
    /* ftyp box starts at offset 4 with type 'ftyp', or we see 'free'/'mdat'/'moov' */
    const uint8_t *t = buf + 4;
    return memcmp(t, "ftyp", 4) == 0
        || memcmp(t, "moov", 4) == 0
        || memcmp(t, "mdat", 4) == 0
        || memcmp(t, "free", 4) == 0
        || memcmp(t, "wide", 4) == 0
        || memcmp(t, "pnot", 4) == 0;
}

typedef struct Mp4State {
    bool     got_ftyp;
    char     brand[5];
    bool     got_mvhd;
    uint64_t duration_ticks;
    uint32_t timescale;
    uint64_t creation_time;
    char     video_codec[5];
    uint16_t video_w, video_h;
    char     audio_codec[5];
    uint16_t audio_channels;
    uint32_t audio_sample_rate;
    uint32_t track_count;
    MetadataList *out;
} Mp4State;

static void walk_boxes(const uint8_t *buf, size_t buf_size,
                       size_t start, size_t end,
                       Mp4State *s, int depth);

static void handle_ftyp(const uint8_t *d, size_t len, Mp4State *s) {
    if (len < 8) return;
    memcpy(s->brand, d, 4); s->brand[4] = 0;
    uint32_t minor = be32(d + 4);
    metadata_add (s->out, "Format Brand", s->brand);
    metadata_addf(s->out, "Minor Version", "%u", minor);
    size_t off = 8;
    char compat[256] = {0}; size_t cpos = 0;
    while (off + 4 <= len && cpos + 6 < sizeof(compat)) {
        char b[5] = {0}; memcpy(b, d + off, 4);
        int w = snprintf(compat + cpos, sizeof(compat) - cpos, "%s%s", cpos ? " " : "", b);
        if (w > 0) cpos += (size_t)w;
        off += 4;
    }
    if (cpos) metadata_add(s->out, "Compatible Brands", compat);
    s->got_ftyp = true;
}

static void handle_mvhd(const uint8_t *d, size_t len, Mp4State *s) {
    if (len < 4) return;
    uint8_t version = d[0];
    char tbuf[48];

    if (version == 1 && len >= 36) {
        s->creation_time  = be64(d + 4);
        /* modification_time = be64(d + 12) */
        s->timescale      = be32(d + 20);
        s->duration_ticks = be64(d + 24);
    } else if (len >= 20) {
        s->creation_time  = be32(d + 4);
        s->timescale      = be32(d + 12);
        s->duration_ticks = be32(d + 16);
    } else return;

    fmt_mac_time(s->creation_time, tbuf, sizeof(tbuf));
    metadata_add(s->out, "Creation Time", tbuf);

    char dbuf[64];
    fmt_duration(s->duration_ticks, s->timescale, dbuf, sizeof(dbuf));
    metadata_add(s->out, "Duration", dbuf);
    metadata_addf(s->out, "Timescale", "%u ticks/sec", s->timescale);
    s->got_mvhd = true;
}

static void handle_tkhd(const uint8_t *d, size_t len, Mp4State *s) {
    if (len < 4) return;
    uint8_t version = d[0];
    uint8_t flags2  = d[3];
    bool    enabled = (flags2 & 0x1) != 0;
    (void)enabled;

    /* Width and height are 4-byte fixed-point (16.16) near the end:
     * v0: at offset 76; v1: at offset 88 */
    size_t wh_off = (version == 1) ? 88 : 76;
    if (wh_off + 8 > len) return;
    uint32_t w_fp = be32(d + wh_off);
    uint32_t h_fp = be32(d + wh_off + 4);
    uint16_t w = (uint16_t)(w_fp >> 16);
    uint16_t h = (uint16_t)(h_fp >> 16);
    if (w > 0 && h > 0) {
        s->video_w = w;
        s->video_h = h;
    }
    s->track_count++;
}

static void handle_hdlr(const uint8_t *d, size_t len, Mp4State *s) {
    if (len < 12) return;
    char handler[5] = {0};
    memcpy(handler, d + 8, 4);
    /* "vide" = video, "soun" = audio, "hint" = streaming, "text" = subtitle */
    if (memcmp(handler, "vide", 4) == 0) {
        metadata_add(s->out, "Video Track", "yes");
    } else if (memcmp(handler, "soun", 4) == 0) {
        metadata_add(s->out, "Audio Track", "yes");
    } else if (memcmp(handler, "subt", 4) == 0 || memcmp(handler, "text", 4) == 0) {
        metadata_add(s->out, "Subtitle Track", "yes");
    }
}

static void handle_stsd(const uint8_t *d, size_t len, Mp4State *s) {
    if (len < 16) return;
    /* uint32_t entry_count = be32(d + 4); */
    const uint8_t *entry = d + 8;
    size_t entry_len = len - 8;
    if (entry_len < 8) return;
    char codec[5] = {0};
    memcpy(codec, entry + 4, 4);

    /* Video: avc1, avc3, hvc1, hev1, av01, vp09, dvhe, ... */
    const char *video_codecs[] = {"avc1","avc3","hvc1","hev1","av01","vp09","dvhe","dvav",NULL};
    for (int i = 0; video_codecs[i]; i++) {
        if (memcmp(codec, video_codecs[i], 4) == 0) {
            memcpy(s->video_codec, codec, 5);
            /* VisualSampleEntry: size(4) + type(4) + reserved(6) + data_ref(2)
             *   + pre_defined(2+2+12+4+4+2+2) + width(2) + height(2) */
            if (entry_len >= 26) {
                s->video_w = be16(entry + 24);
                s->video_h = be16(entry + 26);
            }
            return;
        }
    }

    /* Audio: mp4a, sowt, twos, ulaw, alaw, alac, ac-3, ec-3, Opus, ... */
    const char *audio_codecs[] = {"mp4a","sowt","twos","ulaw","alaw","alac","ac-3","ec-3","Opus",NULL};
    for (int i = 0; audio_codecs[i]; i++) {
        if (memcmp(codec, audio_codecs[i], 4) == 0) {
            memcpy(s->audio_codec, codec, 5);
            /* AudioSampleEntry: size(4) + type(4) + reserved(6) + data_ref(2)
             *  + reserved(8) + channel_count(2) + sample_size(2) + cid(2) + pkt_size(2)
             *  + sample_rate_fixed(4) [high 16 = integer Hz] */
            if (entry_len >= 30) {
                s->audio_channels    = be16(entry + 16);
                s->audio_sample_rate = be32(entry + 24) >> 16;
            }
            return;
        }
    }
}

/* iTunes metadata ilst items: box type is 4 chars; data inside via 'data' box */
static void handle_ilst_item(const char *type, const uint8_t *d, size_t len,
                             MetadataList *out) {
    /* Find nested 'data' box */
    if (len < 16) return;
    const char *key = NULL;
    static const char COPY = '\xa9';
    if      (type[0]==COPY && memcmp(type+1,"nam",3)==0) key = "Title";
    else if (type[0]==COPY && memcmp(type+1,"ART",3)==0) key = "Artist";
    else if (type[0]==COPY && memcmp(type+1,"alb",3)==0) key = "Album";
    else if (type[0]==COPY && memcmp(type+1,"day",3)==0) key = "Year";
    else if (type[0]==COPY && memcmp(type+1,"cmt",3)==0) key = "Comment";
    else if (type[0]==COPY && memcmp(type+1,"gen",3)==0) key = "Genre";
    else if (type[0]==COPY && memcmp(type+1,"lyr",3)==0) key = "Lyrics";
    else if (type[0]==COPY && memcmp(type+1,"wrt",3)==0) key = "Composer";
    else if (type[0]==COPY && memcmp(type+1,"too",3)==0) key = "Encoder";
    else if (memcmp(type, "aART", 4) == 0) key = "Album Artist";
    else if (memcmp(type, "cprt", 4) == 0) key = "Copyright";
    else if (memcmp(type, "trkn", 4) == 0) key = "Track";
    else if (memcmp(type, "disk", 4) == 0) key = "Disc";
    else if (memcmp(type, "tmpo", 4) == 0) key = "BPM";
    else if (memcmp(type, "cpil", 4) == 0) key = "Compilation";
    else if (memcmp(type, "covr", 4) == 0) { metadata_add(out, "Cover Art", "present"); return; }
    if (!key) return;

    /* Walk nested box to find 'data' */
    size_t off = 0;
    while (off + 8 <= len) {
        uint32_t bsz  = be32(d + off);
        if (bsz < 8 || off + bsz > len) break;
        if (memcmp(d + off + 4, "data", 4) == 0 && bsz >= 16) {
            uint32_t type_indicator = be32(d + off + 8);
            const uint8_t *payload  = d + off + 16;
            uint32_t       plen     = bsz - 16;
            if (type_indicator == 1 && plen > 0) {
                /* UTF-8 text */
                char *s = strndup((const char *)payload, plen);
                metadata_add(out, key, s ? s : "");
                free(s);
            } else if (type_indicator == 21 && plen >= 2) {
                /* Integer (track/disc/bpm) */
                if (plen >= 2) metadata_addf(out, key, "%u", be16(payload));
            } else if (type_indicator == 13 || type_indicator == 14) {
                metadata_addf(out, key, "present (%u bytes, type=%u)", plen, type_indicator);
            }
            return;
        }
        off += bsz;
    }
}

static void walk_boxes(const uint8_t *buf, size_t buf_size,
                       size_t start, size_t end,
                       Mp4State *s, int depth) {
    if (depth > 8 || start >= end) return;

    /* Container boxes — recurse into their content */
    static const char *CONTAINERS[] = {
        "moov","trak","mdia","minf","stbl","udta","meta","ilst",
        "dinf","edts","sinf","schi","mvex",NULL
    };

    size_t off = start;
    while (off + 8 <= end && off + 8 <= buf_size) {
        uint32_t size32 = be32(buf + off);
        char     type[5] = {0};
        memcpy(type, buf + off + 4, 4);

        uint64_t box_size;
        size_t   data_start;

        if (size32 == 1) {
            if (off + 16 > end) break;
            box_size   = be64(buf + off + 8);
            data_start = off + 16;
        } else if (size32 == 0) {
            box_size   = end - off;
            data_start = off + 8;
        } else {
            box_size   = size32;
            data_start = off + 8;
        }

        if (box_size < 8 || off + box_size > buf_size) break;
        size_t data_end = off + (size_t)box_size;
        size_t data_len = data_end - data_start;

        const uint8_t *d = buf + data_start;

        /* Check if container */
        bool is_container = false;
        for (int i = 0; CONTAINERS[i]; i++)
            if (memcmp(type, CONTAINERS[i], 4) == 0) { is_container = true; break; }

        if (is_container) {
            /* 'meta' box has a 4-byte version/flags field before its children */
            size_t child_start = data_start + (memcmp(type,"meta",4)==0 ? 4 : 0);
            /* 'ilst' items are themselves containers keyed by tag name */
            if (memcmp(type, "ilst", 4) == 0) {
                size_t ioff = data_start;
                while (ioff + 8 <= data_end && ioff + 8 <= buf_size) {
                    uint32_t isz = be32(buf + ioff);
                    if (isz < 8 || ioff + isz > buf_size) break;
                    handle_ilst_item((const char *)(buf + ioff + 4),
                                     buf + ioff + 8, isz - 8, s->out);
                    ioff += isz;
                }
            } else {
                walk_boxes(buf, buf_size, child_start, data_end, s, depth + 1);
            }
        } else if (memcmp(type, "ftyp", 4) == 0) { handle_ftyp(d, data_len, s);
        } else if (memcmp(type, "mvhd", 4) == 0) { handle_mvhd(d, data_len, s);
        } else if (memcmp(type, "tkhd", 4) == 0) { handle_tkhd(d, data_len, s);
        } else if (memcmp(type, "hdlr", 4) == 0) { handle_hdlr(d, data_len, s);
        } else if (memcmp(type, "stsd", 4) == 0) { handle_stsd(d, data_len, s);
        }
        /* TODO: mdhd for per-track timescale/language (ISO 639-2)
         *       smhd / vmhd for track type confirmation
         *       uuid box for vendor extensions (e.g. 360 video, Dolby Vision)
         *       pssh for DRM info */

        off += (size_t)box_size;
    }
}

int mp4_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 8 || !mp4_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "MP4 / QuickTime");
    metadata_addf(out, "File Size", "%zu bytes", size);

    Mp4State s = { .out = out };
    walk_boxes(buf, size, 0, size, &s, 0);

    if (s.video_w && s.video_h) {
        metadata_addf(out, "Video Dimensions", "%u × %u px", s.video_w, s.video_h);
        if (s.video_codec[0])
            metadata_add(out, "Video Codec", s.video_codec);
    }
    if (s.audio_channels) {
        metadata_addf(out, "Audio Channels",   "%u", s.audio_channels);
        metadata_addf(out, "Audio Sample Rate", "%u Hz", s.audio_sample_rate);
        if (s.audio_codec[0])
            metadata_add(out, "Audio Codec", s.audio_codec);
    }

    file_io_munmap(buf, size);
    return 0;
}
