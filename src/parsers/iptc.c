#include "parsers/iptc.h"

#include <stdio.h>
#include <string.h>

#include "byteorder.h"

#define IPTC_TEXT_MAX 512

static const struct { uint8_t dataset; const char *name; } IPTC_TAGS[] = {
    {  5, "IPTC Object Name"        },
    {  7, "IPTC Edit Status"        },
    { 10, "IPTC Urgency"            },
    { 15, "IPTC Category"           },
    { 20, "IPTC Supplemental Category" },
    { 22, "IPTC Fixture Identifier" },
    { 25, "IPTC Keywords"           },
    { 30, "IPTC Release Date"       },
    { 40, "IPTC Special Instructions" },
    { 55, "IPTC Date Created"       },
    { 60, "IPTC Time Created"       },
    { 62, "IPTC Digital Creation Date" },
    { 65, "IPTC Originating Program" },
    { 70, "IPTC Program Version"    },
    { 80, "IPTC By-line"            },
    { 85, "IPTC By-line Title"      },
    { 90, "IPTC City"               },
    { 92, "IPTC Sublocation"        },
    { 95, "IPTC Province/State"     },
    {100, "IPTC Country Code"       },
    {101, "IPTC Country"            },
    {103, "IPTC Transmission Ref"   },
    {105, "IPTC Headline"           },
    {110, "IPTC Credit"             },
    {115, "IPTC Source"             },
    {116, "IPTC Copyright Notice"   },
    {118, "IPTC Contact"            },
    {120, "IPTC Caption"            },
    {122, "IPTC Caption Writer"     },
    {135, "IPTC Language"           },
};
#define IPTC_TAG_COUNT (sizeof(IPTC_TAGS) / sizeof(IPTC_TAGS[0]))

static const char *dataset_name(uint8_t dataset) {
    for (size_t i = 0; i < IPTC_TAG_COUNT; i++) {
        if (IPTC_TAGS[i].dataset == dataset) return IPTC_TAGS[i].name;
    }
    return NULL;
}

static void emit_string(const uint8_t *p, size_t len,
                        const char *key, MetadataList *out) {
    char text[IPTC_TEXT_MAX];
    size_t w = 0;
    for (size_t i = 0; i < len && w + 1 < sizeof(text); i++) {
        unsigned char c = p[i];
        if (c == 0) break;
        text[w++] = (c >= 0x20 || c == '\t') ? (char)c : ' ';
    }
    while (w > 0 && text[w - 1] == ' ') w--;
    text[w] = 0;
    if (w > 0) metadata_add(out, key, text);
}

static void parse_iptc_datasets(const uint8_t *p, size_t len, MetadataList *out) {
    size_t off = 0;
    int emitted = 0;

    while (off + 5 <= len) {
        if (p[off] != 0x1C) {
            off++;
            continue;
        }

        uint8_t  record  = p[off + 1];
        uint8_t  dataset = p[off + 2];
        uint32_t dlen    = be16(p + off + 3);
        size_t   dstart  = off + 5;

        if (dlen & 0x8000) {
            uint32_t nbytes = dlen & 0x7FFF;
            if (nbytes == 0 || nbytes > 4 || dstart + nbytes > len) break;
            uint32_t big = 0;
            for (uint32_t i = 0; i < nbytes; i++) big = (big << 8) | p[dstart + i];
            dlen   = big;
            dstart += nbytes;
        }

        if (dstart + dlen > len) break;

        if (record == 2) {
            const char *name = dataset_name(dataset);
            if (name) {
                emit_string(p + dstart, dlen, name, out);
                emitted++;
            }
        }

        off = dstart + dlen;
    }

    if (emitted > 0) metadata_addf(out, "IPTC Fields", "%d", emitted);
}

static void parse_resolution(const uint8_t *p, size_t len, MetadataList *out) {
    if (len < 16) return;
    uint32_t hres = be32(p);
    uint32_t vres = be32(p + 8);
    metadata_addf(out, "Photoshop X Resolution", "%u dpi", hres >> 16);
    metadata_addf(out, "Photoshop Y Resolution", "%u dpi", vres >> 16);
}

bool iptc_irb_looks_valid(const uint8_t *p, size_t len) {
    if (len < 12) return false;
    if (memcmp(p, "8BIM", 4) != 0) return false;

    uint8_t namelen = p[6];
    size_t  namesz  = 1 + (size_t)namelen;
    if (namesz & 1) namesz++;
    size_t szoff = 6 + namesz;
    if (szoff + 4 > len) return false;

    uint32_t dsize = be32(p + szoff);
    return szoff + 4 + (uint64_t)dsize <= len;
}

size_t iptc_parse_irb(const uint8_t *p, size_t len, MetadataList *out) {
    size_t off = 0;
    int blocks = 0;

    while (off + 12 <= len) {
        if (memcmp(p + off, "8BIM", 4) != 0) break;

        uint16_t id      = be16(p + off + 4);
        uint8_t  namelen = p[off + 6];
        size_t   namesz  = 1 + (size_t)namelen;
        if (namesz & 1) namesz++;

        size_t szoff = off + 6 + namesz;
        if (szoff + 4 > len) break;

        uint32_t dsize  = be32(p + szoff);
        size_t   dstart = szoff + 4;
        if (dstart + dsize > len) break;

        blocks++;

        switch (id) {
            case 0x0404:
                parse_iptc_datasets(p + dstart, dsize, out);
                break;
            case 0x03ED:
                parse_resolution(p + dstart, dsize, out);
                break;
            case 0x040F:
                metadata_addf(out, "Photoshop ICC Profile", "present (%u bytes)", dsize);
                break;
            case 0x0422:
                metadata_addf(out, "Photoshop EXIF Block", "present (%u bytes)", dsize);
                break;
            case 0x0425:
                metadata_add(out, "Photoshop Caption Digest", "present");
                break;
            default:
                break;
        }

        size_t adv = dsize;
        if (adv & 1) adv++;
        off = dstart + adv;
    }

    if (blocks > 0) metadata_addf(out, "Photoshop IRB Blocks", "%d", blocks);
    return off;
}
