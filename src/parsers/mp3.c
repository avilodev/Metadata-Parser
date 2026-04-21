#include "parsers/mp3.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "file_io.h"

/* ID3v1 genre table (first 80 standard + 16 Winamp extensions) */
static const char *GENRES[] = {
    "Blues","Classic Rock","Country","Dance","Disco","Funk","Grunge","Hip-Hop",
    "Jazz","Metal","New Age","Oldies","Other","Pop","R&B","Rap","Reggae","Rock",
    "Techno","Industrial","Alternative","Ska","Death Metal","Pranks","Soundtrack",
    "Euro-Techno","Ambient","Trip-Hop","Vocal","Jazz+Funk","Fusion","Trance",
    "Classical","Instrumental","Acid","House","Game","Sound Clip","Gospel","Noise",
    "AlternRock","Bass","Soul","Punk","Space","Meditative","Instrumental Pop",
    "Instrumental Rock","Ethnic","Gothic","Darkwave","Techno-Industrial","Electronic",
    "Pop-Folk","Eurodance","Dream","Southern Rock","Comedy","Cult","Gangsta","Top 40",
    "Christian Rap","Pop/Funk","Jungle","Native American","Cabaret","New Wave",
    "Psychedelic","Rave","Showtunes","Trailer","Lo-Fi","Tribal","Acid Punk",
    "Acid Jazz","Polka","Retro","Musical","Rock & Roll","Hard Rock","Folk",
    "Folk/Rock","National Folk","Swing","Fast Fusion","Bebop","Latin","Revival",
    "Celtic","Bluegrass","Avantgarde","Gothic Rock","Progressive Rock",
    "Psychedelic Rock","Symphonic Rock","Slow Rock","Big Band","Chorus",
    "Easy Listening","Acoustic","Humour","Speech","Chanson","Opera","Chamber Music",
    "Sonata","Symphony","Booty Bass","Primus","Porn Groove","Satire","Slow Jam",
    "Club","Tango","Samba","Folklore","Ballad","Power Ballad","Rhythmic Soul",
    "Freestyle","Duet","Punk Rock","Drum Solo","A Cappella","Euro-House","Dance Hall",
    "Goa","Drum & Bass","Club-House","Hardcore Techno","Terror","Indie","BritPop",
    "Negerpunk","Polsk Punk","Beat","Christian Gangsta Rap","Heavy Metal",
    "Black Metal","Crossover","Contemporary Christian","Christian Rock",
    "Merengue","Salsa","Thrash Metal","Anime","JPop","Synthpop","Abstract",
    "Art Rock","Baroque","Bhangra","Big Beat","Breakbeat","Chillout","Downtempo",
    "Dub","EBM","Eclectic","Electro","Electroclash","Emo","Experimental","Garage",
    "Global","IDM","Illbient","Industro-Goth","Jam Band","Krautrock","Leftfield",
    "Lounge","Math Rock","New Romantic","Nu-Breakz","Post-Punk","Post-Rock",
    "Psytrance","Shoegaze","Space Rock","Trop Rock","World Music","Neoclassical",
    "Audiobook","Audio Theatre","Neue Deutsche Welle","Podcast","Indie Rock",
    "G-Funk","Dubstep","Garage Rock","Psybient",
};
#define GENRE_COUNT ((uint8_t)(sizeof(GENRES) / sizeof(GENRES[0])))

static const char *genre_name(uint8_t idx) {
    return idx < GENRE_COUNT ? GENRES[idx] : "Unknown";
}

bool mp3_matches(const uint8_t *buf, size_t len) {
    /* ID3v2 header */
    if (len >= 3 && buf[0] == 'I' && buf[1] == 'D' && buf[2] == '3') return true;
    /* Raw MPEG sync (no ID3) */
    if (len >= 2 && buf[0] == 0xFF && (buf[1] & 0xE0) == 0xE0)       return true;
    return false;
}

static uint32_t synchsafe_to_int(const uint8_t *p) {
    return ((uint32_t)p[0] << 21) | ((uint32_t)p[1] << 14)
         | ((uint32_t)p[2] <<  7) |  (uint32_t)p[3];
}

static void trim_text(char *s, size_t n) {
    if (n == 0) return;
    size_t end = n;
    while (end > 0 && ((unsigned char)s[end-1] < 0x20 || s[end-1] == 0)) end--;
    s[end] = 0;
}

static void emit_text_frame(const char *key, const uint8_t *payload,
                            uint32_t plen, MetadataList *out) {
    if (plen < 1) return;
    uint8_t enc = payload[0];
    const char *text = (const char *)(payload + 1);
    uint32_t tlen    = plen - 1;

    /* Handle UTF-16 BOM: 0xFF 0xFE (LE) or 0xFE 0xFF (BE) */
    if (enc == 1 && tlen >= 2) {
        if ((uint8_t)text[0] == 0xFF && (uint8_t)text[1] == 0xFE) {
            /* UTF-16 LE — extract only the ASCII bytes */
            text += 2; tlen -= 2;
            char tmp[512]; size_t ti = 0;
            for (uint32_t i = 0; i + 1 < tlen && ti + 1 < sizeof(tmp); i += 2)
                if (text[i+1] == 0 && (unsigned char)text[i] >= 0x20)
                    tmp[ti++] = text[i];
            tmp[ti] = 0;
            metadata_add(out, key, tmp);
            return;
        }
        /* UTF-16 BE: skip BOM */
        if ((uint8_t)text[0] == 0xFE && (uint8_t)text[1] == 0xFF) {
            text += 2; tlen -= 2;
            char tmp[512]; size_t ti = 0;
            for (uint32_t i = 0; i + 1 < tlen && ti + 1 < sizeof(tmp); i += 2)
                if (text[i] == 0 && (unsigned char)text[i+1] >= 0x20)
                    tmp[ti++] = text[i+1];
            tmp[ti] = 0;
            metadata_add(out, key, tmp);
            return;
        }
    }

    size_t copy = tlen < 511 ? tlen : 511;
    char tmp[512];
    memcpy(tmp, text, copy);
    tmp[copy] = 0;
    trim_text(tmp, copy);
    metadata_add(out, key, tmp);
}

static const char *frame_name(const char *id) {
    static const struct { const char *id; const char *name; } MAP[] = {
        {"TIT2","Title"},{"TPE1","Artist"},{"TALB","Album"},{"TCON","Genre"},
        {"TDRC","Year"},{"TYER","Year"},{"TRCK","Track"},{"TPOS","Disc"},
        {"TCOM","Composer"},{"TOPE","Original Artist"},{"TORY","Original Year"},
        {"TPUB","Publisher"},{"TCOP","Copyright"},{"TENC","Encoded By"},
        {"TSSE","Encoder Settings"},{"TBPM","BPM"},{"TKEY","Initial Key"},
        {"TLAN","Language"},{"TLEN","Length (ms)"},{"TSRC","ISRC"},
        {"TPE2","Album Artist"},{"TPE3","Conductor"},{"TPE4","Interpreted By"},
        {"TEXT","Lyricist"},{"TFLT","File Type"},{"TMED","Media Type"},
        {"TCMP","Compilation"},{"TDTG","Tagging Time"},{"TDRL","Release Time"},
        {"TDEN","Encoding Time"},{NULL,NULL},
    };
    for (int i = 0; MAP[i].id; i++)
        if (strncmp(id, MAP[i].id, 4) == 0) return MAP[i].name;
    return NULL;
}

static void parse_id3v2(const uint8_t *buf, size_t size, MetadataList *out) {
    if (size < 10) return;

    uint8_t  ver      = buf[3];
    uint8_t  rev      = buf[4];
    uint8_t  flags    = buf[5];
    uint32_t tag_size = synchsafe_to_int(buf + 6);

    metadata_addf(out, "ID3v2 Version", "2.%u.%u", ver, rev);
    if (flags & 0x40) metadata_add(out, "ID3v2 Extended Header", "yes");
    if (flags & 0x10) metadata_add(out, "ID3v2 Footer",          "yes");

    size_t off = 10;
    if (flags & 0x40) {
        /* Skip extended header */
        if (off + 4 > size) return;
        uint32_t ext_size = synchsafe_to_int(buf + off);
        off += ext_size;
    }

    size_t tag_end = 10 + (size_t)tag_size;
    if (tag_end > size) tag_end = size;

    while (off + 10 <= tag_end) {
        char  fid[5] = {0};
        memcpy(fid, buf + off, 4);
        if (fid[0] == 0) break;

        uint32_t fsize;
        if (ver >= 4)
            fsize = synchsafe_to_int(buf + off + 4);
        else
            fsize = ((uint32_t)buf[off+4] << 24) | ((uint32_t)buf[off+5] << 16)
                  | ((uint32_t)buf[off+6] << 8)  |  (uint32_t)buf[off+7];

        off += 10;
        if (off + fsize > tag_end) break;

        const uint8_t *payload = buf + off;

        if (fid[0] == 'T' && fid[1] != 'X') {
            const char *name = frame_name(fid);
            char key[64];
            if (name) snprintf(key, sizeof(key), "%s", name);
            else      snprintf(key, sizeof(key), "ID3:%s", fid);

            if (strncmp(fid, "TCON", 4) == 0 && fsize >= 2) {
                /* Genre: may be "(N)" numeric reference */
                const char *g = (const char *)(payload + 1);
                uint32_t glen = fsize - 1;
                if (glen > 0 && g[0] == '(') {
                    char *end;
                    long idx = strtol(g + 1, &end, 10);
                    if (*end == ')' && idx >= 0 && idx < GENRE_COUNT)
                        metadata_add(out, key, genre_name((uint8_t)idx));
                    else
                        emit_text_frame(key, payload, fsize, out);
                } else {
                    emit_text_frame(key, payload, fsize, out);
                }
            } else {
                emit_text_frame(key, payload, fsize, out);
            }
        } else if (strncmp(fid, "COMM", 4) == 0 && fsize >= 4) {
            /* Comment: encoding(1) + lang(3) + description + \0 + text */
            char lang[4] = {0};
            memcpy(lang, payload + 1, 3);
            /* Skip past descriptor (null-terminated) */
            size_t desc_off = 4;
            while (desc_off < fsize && payload[desc_off] != 0) desc_off++;
            desc_off++;
            if (desc_off < fsize) {
                char key[32]; snprintf(key, sizeof(key), "Comment (%s)", lang);
                emit_text_frame(key, payload + desc_off - 1, fsize - desc_off + 1, out);
            }
        } else if (strncmp(fid, "APIC", 4) == 0 && fsize >= 4) {
            metadata_addf(out, "Attached Picture", "present (%u bytes)", fsize);
        } else if (strncmp(fid, "USLT", 4) == 0 && fsize >= 4) {
            metadata_add(out, "Lyrics", "present (unsynchronised)");
        } else if (strncmp(fid, "SYLT", 4) == 0) {
            metadata_add(out, "Lyrics", "present (synchronised)");
        } else if (strncmp(fid, "TXXX", 4) == 0 && fsize >= 2) {
            /* User-defined text: encoding(1) + desc\0 + value */
            size_t doff = 1;
            while (doff < fsize && payload[doff] != 0) doff++;
            doff++;
            char desc[128] = {0};
            size_t dlen = (doff - 2) < sizeof(desc)-1 ? doff-2 : sizeof(desc)-1;
            memcpy(desc, payload + 1, dlen);
            char key[160]; snprintf(key, sizeof(key), "TXXX:%s", desc);
            if (doff < fsize) emit_text_frame(key, payload + doff - 1, fsize - doff + 1, out);
        } else if (strncmp(fid, "UFID", 4) == 0) {
            metadata_add(out, "Unique File ID", "present");
        }

        off += fsize;
    }
}

static void parse_id3v1(const uint8_t *tag, MetadataList *out) {
    /* 128-byte tag: "TAG" + title(30) + artist(30) + album(30) + year(4)
     *               + comment(28 or 30) + [track(1)] + genre(1) */
    char tmp[32];
    #define V1_STR(key, src, n) \
        do { memcpy(tmp, src, n); tmp[n] = 0; trim_text(tmp, n); \
             if (tmp[0]) metadata_add(out, key, tmp); } while(0)

    metadata_add(out, "ID3v1", "present");
    V1_STR("Title",  tag + 3,  30);
    V1_STR("Artist", tag + 33, 30);
    V1_STR("Album",  tag + 63, 30);
    V1_STR("Year",   tag + 93, 4);

    /* ID3v1.1: if byte 125 is 0, byte 126 is track number */
    if (tag[125] == 0 && tag[126] != 0) {
        V1_STR("Comment", tag + 97, 28);
        metadata_addf(out, "Track", "%u", tag[126]);
    } else {
        V1_STR("Comment", tag + 97, 30);
    }

    metadata_add(out, "Genre", genre_name(tag[127]));
    #undef V1_STR
}

/* Detect MPEG frame header and report bitrate/sample rate/channels */
static void parse_mpeg_frame(const uint8_t *buf, size_t size, size_t start, MetadataList *out) {
    static const int BITRATES[2][3][16] = {
        { /* MPEG1 */
            {0,32,64,96,128,160,192,224,256,288,320,352,384,416,448,0}, /* L1 */
            {0,32,48,56,64,80,96,112,128,160,192,224,256,320,384,0},    /* L2 */
            {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0},     /* L3 */
        },
        { /* MPEG2/2.5 */
            {0,32,48,56,64,80,96,112,128,144,160,176,192,224,256,0},    /* L1 */
            {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0},         /* L2 */
            {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0},         /* L3 */
        },
    };
    static const int SAMPLE_RATES[3][3] = {
        {44100,48000,32000}, /* MPEG1 */
        {22050,24000,16000}, /* MPEG2 */
        {11025,12000,8000},  /* MPEG2.5 */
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

        int mpeg_v = (ver_id == 3) ? 0 : 1;   /* 0=MPEG1, 1=MPEG2/2.5 */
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

    /* ID3v2 at start */
    if (size >= 10 && buf[0] == 'I' && buf[1] == 'D' && buf[2] == '3') {
        uint32_t tag_size = synchsafe_to_int(buf + 6);
        id3v2_end = 10 + (size_t)tag_size;
        if (id3v2_end > size) id3v2_end = size;
        parse_id3v2(buf, id3v2_end, out);
    }

    /* ID3v1 at end (128 bytes) */
    if (size >= 128) {
        const uint8_t *v1 = buf + size - 128;
        if (v1[0] == 'T' && v1[1] == 'A' && v1[2] == 'G')
            parse_id3v1(v1, out);
    }

    /* MPEG frame header for bitrate/sample rate */
    parse_mpeg_frame(buf, size, id3v2_end, out);

    file_io_munmap(buf, size);
    return 0;
}
