#include "parsers/icc.h"

#include <stdio.h>
#include <string.h>

#include "byteorder.h"

#define ICC_HEADER_SIZE 128
#define ICC_TEXT_MAX    256

static void fourcc(const uint8_t *p, char *dst) {
    for (int i = 0; i < 4; i++) {
        unsigned char c = p[i];
        dst[i] = (c >= 0x20 && c < 0x7F) ? (char)c : ' ';
    }
    dst[4] = 0;
    int end = 4;
    while (end > 0 && dst[end - 1] == ' ') dst[--end] = 0;
}

static const char *device_class(const char *cc) {
    if (strcmp(cc, "scnr") == 0) return "Input device";
    if (strcmp(cc, "mntr") == 0) return "Display device";
    if (strcmp(cc, "prtr") == 0) return "Output device";
    if (strcmp(cc, "link") == 0) return "DeviceLink";
    if (strcmp(cc, "spac") == 0) return "ColorSpace conversion";
    if (strcmp(cc, "abst") == 0) return "Abstract";
    if (strcmp(cc, "nmcl") == 0) return "NamedColor";
    return NULL;
}

static const char *rendering_intent(uint32_t v) {
    switch (v) {
        case 0: return "Perceptual";
        case 1: return "Media-Relative Colorimetric";
        case 2: return "Saturation";
        case 3: return "ICC-Absolute Colorimetric";
    }
    return "unknown";
}

static const char *platform_name(const char *cc) {
    if (strcmp(cc, "APPL") == 0) return "Apple";
    if (strcmp(cc, "MSFT") == 0) return "Microsoft";
    if (strcmp(cc, "SGI")  == 0) return "Silicon Graphics";
    if (strcmp(cc, "SUNW") == 0) return "Sun Microsystems";
    if (strcmp(cc, "TGNT") == 0) return "Taligent";
    return NULL;
}

bool icc_looks_valid(const uint8_t *p, size_t len) {
    if (len < ICC_HEADER_SIZE + 4) return false;
    if (memcmp(p + 36, "acsp", 4) != 0) return false;

    uint32_t size = be32(p);
    if (size < ICC_HEADER_SIZE + 4 || size > len) return false;

    char cls[5];
    fourcc(p + 12, cls);
    return device_class(cls) != NULL;
}

static void emit_text_tag(const uint8_t *tag, uint32_t tsize,
                          const char *key, MetadataList *out) {
    if (tsize < 12) return;
    char text[ICC_TEXT_MAX];

    if (memcmp(tag, "desc", 4) == 0) {
        uint32_t n = be32(tag + 8);
        if (n == 0 || 12 + n > tsize) return;
        if (n > sizeof(text)) n = sizeof(text);
        size_t w = 0;
        for (uint32_t i = 0; i < n - 1 && w + 1 < sizeof(text); i++) {
            unsigned char c = tag[12 + i];
            if (c == 0) break;
            if (c >= 0x20 && c < 0x7F) text[w++] = (char)c;
        }
        text[w] = 0;
        if (w > 0) metadata_add(out, key, text);
        return;
    }

    if (memcmp(tag, "mluc", 4) == 0) {
        if (tsize < 28) return;
        uint32_t count = be32(tag + 8);
        if (count == 0) return;
        uint32_t slen = be32(tag + 20);
        uint32_t soff = be32(tag + 24);
        if (soff + slen > tsize || slen < 2) return;
        size_t w = 0;
        for (uint32_t i = 0; i + 1 < slen && w + 1 < sizeof(text); i += 2) {
            unsigned char hi = tag[soff + i];
            unsigned char lo = tag[soff + i + 1];
            if (hi == 0 && lo >= 0x20 && lo < 0x7F) text[w++] = (char)lo;
        }
        text[w] = 0;
        if (w > 0) metadata_add(out, key, text);
        return;
    }

    if (memcmp(tag, "text", 4) == 0) {
        size_t w = 0;
        for (uint32_t i = 8; i < tsize && w + 1 < sizeof(text); i++) {
            unsigned char c = tag[i];
            if (c == 0) break;
            if (c >= 0x20 && c < 0x7F) text[w++] = (char)c;
        }
        text[w] = 0;
        if (w > 0) metadata_add(out, key, text);
    }
}

static void walk_tags(const uint8_t *p, uint32_t size, MetadataList *out) {
    if (size < ICC_HEADER_SIZE + 4) return;
    uint32_t count = be32(p + ICC_HEADER_SIZE);
    if (count == 0 || count > 256) return;
    if (ICC_HEADER_SIZE + 4 + (uint64_t)count * 12 > size) return;

    metadata_addf(out, "ICC Tag Count", "%u", count);

    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *e = p + ICC_HEADER_SIZE + 4 + i * 12;
        char sig[5];
        fourcc(e, sig);
        uint32_t toff  = be32(e + 4);
        uint32_t tsize = be32(e + 8);
        if (toff < ICC_HEADER_SIZE || tsize < 8) continue;
        if ((uint64_t)toff + tsize > size) continue;

        const uint8_t *tag = p + toff;
        if      (strcmp(sig, "desc") == 0) emit_text_tag(tag, tsize, "ICC Description", out);
        else if (strcmp(sig, "cprt") == 0) emit_text_tag(tag, tsize, "ICC Copyright",   out);
        else if (strcmp(sig, "dmnd") == 0) emit_text_tag(tag, tsize, "ICC Manufacturer", out);
        else if (strcmp(sig, "dmdd") == 0) emit_text_tag(tag, tsize, "ICC Model",       out);
    }
}

void icc_parse(const uint8_t *p, size_t len, MetadataList *out) {
    if (!icc_looks_valid(p, len)) return;

    uint32_t size = be32(p);
    char cc[5];

    metadata_addf(out, "ICC Profile Size", "%u bytes", size);
    metadata_addf(out, "ICC Version", "%u.%u.%u",
                  p[8], (unsigned)(p[9] >> 4), (unsigned)(p[9] & 0x0F));

    fourcc(p + 12, cc);
    const char *cls = device_class(cc);
    metadata_addf(out, "ICC Device Class", "%s (%s)", cls ? cls : "unknown", cc);

    fourcc(p + 16, cc);
    metadata_add(out, "ICC Color Space", cc);

    fourcc(p + 20, cc);
    metadata_add(out, "ICC Connection Space", cc);

    if (be16(p + 24) != 0) {
        metadata_addf(out, "ICC Created", "%04u-%02u-%02u %02u:%02u:%02u",
                      be16(p + 24), be16(p + 26), be16(p + 28),
                      be16(p + 30), be16(p + 32), be16(p + 34));
    }

    fourcc(p + 40, cc);
    if (cc[0]) {
        const char *plat = platform_name(cc);
        metadata_addf(out, "ICC Platform", "%s", plat ? plat : cc);
    }

    fourcc(p + 4, cc);
    if (cc[0]) metadata_add(out, "ICC CMM", cc);

    fourcc(p + 48, cc);
    if (cc[0]) metadata_add(out, "ICC Device Manufacturer", cc);

    fourcc(p + 52, cc);
    if (cc[0]) metadata_add(out, "ICC Device Model", cc);

    metadata_add(out, "ICC Rendering Intent", rendering_intent(be32(p + 64)));

    fourcc(p + 80, cc);
    if (cc[0]) metadata_add(out, "ICC Creator", cc);

    walk_tags(p, size, out);
}
