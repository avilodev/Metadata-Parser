#include "parsers/xmp.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define XMP_VALUE_MAX 1024

static const char *XMP_PROPS[] = {
    "dc:title", "dc:creator", "dc:description", "dc:subject", "dc:rights",
    "dc:format", "dc:date", "dc:publisher", "dc:identifier",
    "xmp:CreateDate", "xmp:ModifyDate", "xmp:MetadataDate", "xmp:CreatorTool",
    "xmp:Rating", "xmp:Label", "xmp:Nickname",
    "photoshop:DateCreated", "photoshop:Credit", "photoshop:Headline",
    "photoshop:City", "photoshop:State", "photoshop:Country",
    "photoshop:AuthorsPosition", "photoshop:CaptionWriter",
    "photoshop:Instructions", "photoshop:Source", "photoshop:ColorMode",
    "tiff:Make", "tiff:Model", "tiff:Orientation", "tiff:ImageWidth",
    "tiff:ImageLength", "tiff:XResolution", "tiff:YResolution", "tiff:Software",
    "exif:DateTimeOriginal", "exif:ExposureTime", "exif:FNumber",
    "exif:ISOSpeedRatings", "exif:FocalLength", "exif:ExposureProgram",
    "exif:MeteringMode", "exif:Flash", "exif:ColorSpace",
    "exif:GPSLatitude", "exif:GPSLongitude", "exif:GPSAltitude",
    "exifEX:LensModel", "aux:Lens", "aux:SerialNumber", "aux:FirmwareVersion",
    "pdf:Producer", "pdf:Keywords", "pdf:PDFVersion", "pdf:Trapped",
    "xmpMM:DocumentID", "xmpMM:InstanceID", "xmpMM:OriginalDocumentID",
    "xmpRights:Marked", "xmpRights:WebStatement", "xmpRights:UsageTerms",
    "Iptc4xmpCore:Location", "Iptc4xmpCore:CountryCode",
    "xmpDM:artist", "xmpDM:album", "xmpDM:genre", "xmpDM:trackNumber",
    "crs:Version", "crs:ProcessVersion",
};
#define XMP_PROP_COUNT (sizeof(XMP_PROPS) / sizeof(XMP_PROPS[0]))

static bool mem_find(const uint8_t *hay, size_t hlen,
                     const char *needle, size_t from, size_t *pos_out) {
    size_t nlen = strlen(needle);
    if (nlen == 0 || hlen < nlen) return false;
    for (size_t i = from; i + nlen <= hlen; i++) {
        const uint8_t *q = memchr(hay + i, needle[0], hlen - nlen - i + 1);
        if (!q) return false;
        i = (size_t)(q - hay);
        if (memcmp(q, needle, nlen) == 0) {
            *pos_out = i;
            return true;
        }
    }
    return false;
}

static void xml_unescape(char *s) {
    char *r = s, *w = s;
    while (*r) {
        if (*r != '&') {
            *w++ = *r++;
            continue;
        }
        if      (strncmp(r, "&amp;",  5) == 0) { *w++ = '&';  r += 5; }
        else if (strncmp(r, "&lt;",   4) == 0) { *w++ = '<';  r += 4; }
        else if (strncmp(r, "&gt;",   4) == 0) { *w++ = '>';  r += 4; }
        else if (strncmp(r, "&quot;", 6) == 0) { *w++ = '"';  r += 6; }
        else if (strncmp(r, "&apos;", 6) == 0) { *w++ = '\''; r += 6; }
        else if (strncmp(r, "&#", 2) == 0) {
            int base = (r[2] == 'x' || r[2] == 'X') ? 16 : 10;
            char *digits = r + (base == 16 ? 3 : 2);
            long code = 0;
            char *d = digits;
            while (*d && *d != ';') {
                int v;
                if      (*d >= '0' && *d <= '9') v = *d - '0';
                else if (base == 16 && *d >= 'a' && *d <= 'f') v = *d - 'a' + 10;
                else if (base == 16 && *d >= 'A' && *d <= 'F') v = *d - 'A' + 10;
                else break;
                code = code * base + v;
                d++;
            }
            if (*d == ';' && d > digits && code >= 0x20 && code <= 0x10FFFF) {
                if (code < 0x80) {
                    *w++ = (char)code;
                } else if (code < 0x800) {
                    *w++ = (char)(0xC0 | (code >> 6));
                    *w++ = (char)(0x80 | (code & 0x3F));
                } else if (code < 0x10000) {
                    *w++ = (char)(0xE0 | (code >> 12));
                    *w++ = (char)(0x80 | ((code >> 6) & 0x3F));
                    *w++ = (char)(0x80 | (code & 0x3F));
                } else {
                    *w++ = (char)(0xF0 | (code >> 18));
                    *w++ = (char)(0x80 | ((code >> 12) & 0x3F));
                    *w++ = (char)(0x80 | ((code >> 6) & 0x3F));
                    *w++ = (char)(0x80 | (code & 0x3F));
                }
                r = d + 1;
            } else {
                *w++ = *r++;
            }
        }
        else *w++ = *r++;
    }
    *w = 0;
}

static void strip_tags(char *s) {
    char *r = s, *w = s;
    int depth = 0;
    while (*r) {
        if (*r == '<')      { depth++; r++; }
        else if (*r == '>') { if (depth > 0) depth--; r++; }
        else if (depth > 0) { r++; }
        else                { *w++ = *r++; }
    }
    *w = 0;
}

static void unwrap_rdf_li(char *s) {
    char joined[XMP_VALUE_MAX];
    size_t jlen = 0;
    int items = 0;
    char *cur = s;

    while ((cur = strstr(cur, "<rdf:li")) != NULL) {
        char *gt = strchr(cur, '>');
        if (!gt) break;
        char *end = strstr(gt, "</rdf:li>");
        if (!end) break;

        size_t vlen = (size_t)(end - (gt + 1));
        if (items > 0 && jlen + 2 < sizeof(joined)) {
            joined[jlen++] = ',';
            joined[jlen++] = ' ';
        }
        if (jlen + vlen >= sizeof(joined)) vlen = sizeof(joined) - jlen - 1;
        memcpy(joined + jlen, gt + 1, vlen);
        jlen += vlen;
        items++;
        cur = end + 9;
        if (items >= 16) break;
    }

    if (items == 0) return;
    joined[jlen] = 0;
    strip_tags(joined);
    memcpy(s, joined, jlen + 1);
}

static void collapse_ws(char *s) {
    char *r = s, *w = s;
    while (*r && (unsigned char)*r <= ' ') r++;
    bool space = false;
    while (*r) {
        if ((unsigned char)*r <= ' ') {
            space = true;
            r++;
            continue;
        }
        if (space && w != s) *w++ = ' ';
        space = false;
        *w++ = *r++;
    }
    *w = 0;
}

static void emit(MetadataList *out, const char *prop, char *val) {
    xml_unescape(val);
    collapse_ws(val);
    if (val[0] == 0) return;
    char key[96];
    snprintf(key, sizeof(key), "XMP %s", prop);
    metadata_add(out, key, val);
}

static bool elem_value(const uint8_t *p, size_t len, const char *prop,
                       char *dst, size_t dstsz) {
    char open[80], close[80];
    snprintf(open,  sizeof(open),  "<%s",   prop);
    snprintf(close, sizeof(close), "</%s>", prop);

    size_t pos = 0;
    size_t from = 0;
    while (mem_find(p, len, open, from, &pos)) {
        size_t after = pos + strlen(open);
        if (after >= len) return false;
        char delim = (char)p[after];
        if (delim != '>' && delim != ' ' && delim != '\t' &&
            delim != '\n' && delim != '\r' && delim != '/') {
            from = pos + 1;
            continue;
        }

        size_t gt = after;
        while (gt < len && p[gt] != '>') gt++;
        if (gt >= len) return false;
        if (p[gt - 1] == '/') return false;

        size_t content = gt + 1;
        size_t end = 0;
        if (!mem_find(p, len, close, content, &end)) return false;
        if (end < content) return false;

        size_t vlen = end - content;
        if (vlen >= dstsz) vlen = dstsz - 1;
        memcpy(dst, p + content, vlen);
        dst[vlen] = 0;
        unwrap_rdf_li(dst);
        strip_tags(dst);
        return true;
    }
    return false;
}

static bool attr_value(const uint8_t *p, size_t len, const char *prop,
                       char *dst, size_t dstsz) {
    for (int pass = 0; pass < 2; pass++) {
        char needle[80];
        char quote = pass == 0 ? '"' : '\'';
        snprintf(needle, sizeof(needle), "%s=%c", prop, quote);

        size_t pos = 0;
        size_t from = 0;
        while (mem_find(p, len, needle, from, &pos)) {
            if (pos == 0 || (char)p[pos - 1] > ' ') {
                from = pos + 1;
                continue;
            }
            size_t start = pos + strlen(needle);
            size_t end = start;
            while (end < len && (char)p[end] != quote) end++;
            if (end >= len) return false;

            size_t vlen = end - start;
            if (vlen >= dstsz) vlen = dstsz - 1;
            memcpy(dst, p + start, vlen);
            dst[vlen] = 0;
            return true;
        }
    }
    return false;
}

void xmp_parse(const uint8_t *p, size_t len, MetadataList *out) {
    if (!p || len < 16) return;

    static const char OPEN[]  = "<x:xmpmeta";
    static const char CLOSE[] = "</x:xmpmeta>";
    size_t start = 0;
    size_t end   = 0;
    if (mem_find(p, len, OPEN, 0, &start) &&
        mem_find(p, len, CLOSE, start, &end)) {
        p   += start;
        len  = end + sizeof(CLOSE) - 1 - start;
    }

    metadata_addf(out, "XMP", "present (%zu bytes)", len);

    char val[XMP_VALUE_MAX];
    if (attr_value(p, len, "x:xmptk", val, sizeof(val))) {
        emit(out, "Toolkit", val);
    }

    for (size_t i = 0; i < XMP_PROP_COUNT; i++) {
        const char *prop = XMP_PROPS[i];
        if (elem_value(p, len, prop, val, sizeof(val))) {
            emit(out, prop, val);
        } else if (attr_value(p, len, prop, val, sizeof(val))) {
            emit(out, prop, val);
        }
    }
}
