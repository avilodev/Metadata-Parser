#include "parsers/id3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

uint32_t id3_synchsafe(const uint8_t *p) {
    return ((uint32_t)p[0] << 21) | ((uint32_t)p[1] << 14)
         | ((uint32_t)p[2] <<  7) |  (uint32_t)p[3];
}

bool id3v2_looks_valid(const uint8_t *p, size_t len) {
    if (len < 20) return false;
    if (p[0] != 'I' || p[1] != 'D' || p[2] != '3') return false;
    if (p[3] < 3 || p[3] > 4) return false;
    if (p[4] == 0xFF) return false;
    for (int i = 6; i < 10; i++) {
        if (p[i] & 0x80) return false;
    }

    uint32_t tag_size = id3_synchsafe(p + 6);
    if (tag_size < 10) return false;

    if (p[5] & 0x40) return true;

    size_t avail = len - 10;
    if (tag_size < avail) avail = tag_size;
    if (avail < 10) return false;

    const uint8_t *f = p + 10;
    for (int i = 0; i < 4; i++) {
        if (!((f[i] >= 'A' && f[i] <= 'Z') || (f[i] >= '0' && f[i] <= '9'))) {
            return false;
        }
    }

    uint32_t fsize = (p[3] >= 4)
        ? id3_synchsafe(f + 4)
        : ((uint32_t)f[4] << 24) | ((uint32_t)f[5] << 16)
        | ((uint32_t)f[6] <<  8) |  (uint32_t)f[7];

    return fsize > 0 && fsize <= tag_size;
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

    if (enc == 1 && tlen >= 2) {
        if ((uint8_t)text[0] == 0xFF && (uint8_t)text[1] == 0xFE) {
            text += 2; tlen -= 2;
            char tmp[512]; size_t ti = 0;
            for (uint32_t i = 0; i + 1 < tlen && ti + 1 < sizeof(tmp); i += 2)
                if (text[i+1] == 0 && (unsigned char)text[i] >= 0x20)
                    tmp[ti++] = text[i];
            tmp[ti] = 0;
            metadata_add(out, key, tmp);
            return;
        }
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

void id3v2_parse(const uint8_t *buf, size_t size, MetadataList *out) {
    if (size < 10) return;

    uint8_t  ver      = buf[3];
    uint8_t  rev      = buf[4];
    uint8_t  flags    = buf[5];
    uint32_t tag_size = id3_synchsafe(buf + 6);

    metadata_addf(out, "ID3v2 Version", "2.%u.%u", ver, rev);
    if (flags & 0x40) metadata_add(out, "ID3v2 Extended Header", "yes");
    if (flags & 0x10) metadata_add(out, "ID3v2 Footer",          "yes");

    size_t off = 10;
    if (flags & 0x40) {
        if (off + 4 > size) return;
        uint32_t ext_size = id3_synchsafe(buf + off);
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
            fsize = id3_synchsafe(buf + off + 4);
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
            char lang[4] = {0};
            memcpy(lang, payload + 1, 3);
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

void id3v1_parse(const uint8_t *tag, MetadataList *out) {
    char tmp[32];
    #define V1_STR(key, src, n) \
        do { memcpy(tmp, src, n); tmp[n] = 0; trim_text(tmp, n); \
             if (tmp[0]) metadata_add(out, key, tmp); } while(0)

    metadata_add(out, "ID3v1", "present");
    V1_STR("Title",  tag + 3,  30);
    V1_STR("Artist", tag + 33, 30);
    V1_STR("Album",  tag + 63, 30);
    V1_STR("Year",   tag + 93, 4);

    if (tag[125] == 0 && tag[126] != 0) {
        V1_STR("Comment", tag + 97, 28);
        metadata_addf(out, "Track", "%u", tag[126]);
    } else {
        V1_STR("Comment", tag + 97, 30);
    }

    metadata_add(out, "Genre", genre_name(tag[127]));
    #undef V1_STR
}
