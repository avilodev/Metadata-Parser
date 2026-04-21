#include "parsers/pdf.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "file_io.h"

bool pdf_matches(const uint8_t *buf, size_t len) {
    return len >= 5 && memcmp(buf, "%PDF-", 5) == 0;
}

/* Scan backward from `end` to find `needle`. Returns pointer or NULL. */
static const uint8_t *memrmem(const uint8_t *buf, size_t len,
                               const char *needle, size_t nlen) {
    if (len < nlen) return NULL;
    for (size_t i = len - nlen; ; i--) {
        if (memcmp(buf + i, needle, nlen) == 0) return buf + i;
        if (i == 0) break;
    }
    return NULL;
}

/* Parse a decimal integer from `p`, return value; advance `p` past digits. */
static long parse_long(const uint8_t *p, const uint8_t *end) {
    while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    long v = 0;
    while (p < end && *p >= '0' && *p <= '9') { v = v * 10 + (*p++ - '0'); }
    return v;
}

/* Extract a PDF string value following /Key — handles (literal) and <hex>. */
static bool extract_pdf_string(const uint8_t *p, const uint8_t *end,
                               char *out, size_t outlen) {
    /* Skip whitespace */
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    if (p >= end) return false;

    if (*p == '(') {
        /* Literal string — read until balanced ')' */
        p++;
        size_t pos = 0; int depth = 1;
        while (p < end && depth > 0 && pos + 1 < outlen) {
            if (*p == '\\' && p + 1 < end) {
                p++;
                char esc = 0;
                switch (*p) {
                    case 'n': esc = '\n'; break; case 'r': esc = '\r'; break;
                    case 't': esc = '\t'; break; case 'b': esc = '\b'; break;
                    case 'f': esc = '\f'; break; case '(': esc = '(';  break;
                    case ')': esc = ')';  break; case '\\': esc = '\\'; break;
                    default:  esc = *p;
                }
                if (pos + 1 < outlen) out[pos++] = esc;
                p++;
            } else if (*p == '(') { depth++; out[pos++] = (char)*p++; }
            else if (*p == ')') { depth--; if (depth > 0) out[pos++] = (char)*p; p++; }
            else {
                /* Filter BOM bytes for UTF-16 strings */
                if (pos == 0 && (uint8_t)*p == 0xFE && p + 1 < end && (uint8_t)p[1] == 0xFF) {
                    p += 2; /* UTF-16 BE BOM */
                    while (p + 1 < end && depth > 0 && pos + 1 < outlen) {
                        if (*p == 0 && *(p+1) != ')') {
                            if (isprint((unsigned char)*(p+1))) out[pos++] = (char)*(p+1);
                            p += 2;
                        } else if (*(p+1) == ')') { depth--; p += 2; }
                        else { p += 2; }
                    }
                    break;
                }
                out[pos++] = (char)*p++;
            }
        }
        out[pos] = 0;
        /* Strip trailing whitespace */
        while (pos > 0 && (out[pos-1] == '\r' || out[pos-1] == '\n' || out[pos-1] == ' '))
            out[--pos] = 0;
        return pos > 0;
    }

    if (*p == '<') {
        /* Hex string */
        p++;
        size_t pos = 0;
        while (p < end && *p != '>' && pos + 1 < outlen) {
            while (p < end && (*p == ' ' || *p == '\n' || *p == '\r')) p++;
            if (p >= end || *p == '>') break;
            char hi = (char)*p++;
            while (p < end && (*p == ' ' || *p == '\n' || *p == '\r')) p++;
            char lo = (p < end && *p != '>') ? (char)*p++ : '0';
            int hv = isdigit((unsigned char)hi) ? hi - '0' : tolower((unsigned char)hi) - 'a' + 10;
            int lv = isdigit((unsigned char)lo) ? lo - '0' : tolower((unsigned char)lo) - 'a' + 10;
            char c = (char)((hv << 4) | lv);
            if (c && isprint((unsigned char)c)) out[pos++] = c;
        }
        out[pos] = 0;
        return pos > 0;
    }
    return false;
}

/* Scan `region` for /Key followed by a value and add to metadata. */
static void extract_info_key(const uint8_t *region, size_t rlen,
                             const char *pdf_key, const char *meta_key,
                             MetadataList *out) {
    char needle[64]; snprintf(needle, sizeof(needle), "/%s", pdf_key);
    size_t nlen = strlen(needle);
    for (size_t i = 0; i + nlen < rlen; i++) {
        if (memcmp(region + i, needle, nlen) == 0) {
            char val[512] = {0};
            if (extract_pdf_string(region + i + nlen,
                                   region + rlen, val, sizeof(val)))
                metadata_add(out, meta_key, val);
            return;
        }
    }
}

int pdf_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (!pdf_matches(buf, size)) { file_io_munmap(buf, size); return -1; }

    metadata_add (out, "Format",    "PDF");
    metadata_addf(out, "File Size", "%zu bytes", size);

    /* Version line: "%PDF-X.Y" */
    size_t vi = 5, vstart = 5;
    while (vi < size && vi - vstart < 8 && buf[vi] != '\r' && buf[vi] != '\n') vi++;
    char ver[16] = {0};
    size_t vlen = vi - vstart;
    if (vlen >= sizeof(ver)) vlen = sizeof(ver) - 1;
    memcpy(ver, buf + vstart, vlen);
    metadata_add(out, "Version", ver);

    /* Count %%EOF markers (each = one revision) */
    size_t eof_count = 0;
    for (size_t i = 0; i + 5 <= size; i++)
        if (memcmp(buf + i, "%%EOF", 5) == 0) { eof_count++; i += 4; }
    metadata_addf(out, "Revisions", "%zu", eof_count);

    /* Detect encrypted and linearized flags quickly */
    static const uint8_t ENCRYPT[] = "/Encrypt";
    static const uint8_t LINEAR[]  = "/Linearized";
    bool encrypted   = false;
    bool linearized  = false;
    size_t scan_end = size < 65536 ? size : 65536;
    for (size_t i = 0; i < scan_end; i++) {
        if (!encrypted  && i + 8 <= scan_end && memcmp(buf + i, ENCRYPT, 8) == 0) encrypted = true;
        if (!linearized && i + 11 <= scan_end && memcmp(buf + i, LINEAR, 11) == 0) linearized = true;
        if (encrypted && linearized) break;
    }
    if (encrypted)  metadata_add(out, "Encrypted",  "yes");
    if (linearized) metadata_add(out, "Linearized", "yes (fast web view)");

    /* Find startxref near end of file (scan last 1024 bytes) */
    size_t tail_start = size >= 1024 ? size - 1024 : 0;
    const uint8_t *sxref = memrmem(buf + tail_start, size - tail_start, "startxref", 9);
    if (!sxref) goto done;

    const uint8_t *after_sxref = sxref + 9;
    while (after_sxref < buf + size && (*after_sxref == ' ' || *after_sxref == '\r' || *after_sxref == '\n'))
        after_sxref++;
    long xref_off = parse_long(after_sxref, buf + size);
    if (xref_off <= 0 || (size_t)xref_off >= size) goto done;

    /* Find "trailer" keyword — scan forward from xref offset */
    const uint8_t *trailer_pos = NULL;
    size_t search_start = (size_t)xref_off;
    size_t search_end   = size;
    for (size_t i = search_start; i + 7 <= search_end; i++) {
        if (memcmp(buf + i, "trailer", 7) == 0) { trailer_pos = buf + i; break; }
    }
    if (!trailer_pos) {
        /* xref stream (PDF 1.5+): integer at xref_off means it's an object, not a table */
        /* TODO: decompress and parse xref stream object to get /Info and /Root refs */
        metadata_add(out, "XRef Type", "compressed stream (PDF 1.5+) — TODO parse");
        goto done;
    }

    /* Trailer dict spans from trailer to %%EOF — use as search region */
    size_t trailer_len = (size_t)(buf + size - trailer_pos);
    if (trailer_len > 4096) trailer_len = 4096;

    metadata_add(out, "XRef Type", "traditional table");

    /* Extract /Info object reference (e.g., "5 0 R") — then find that object in file */
    const char *info_key = "/Info";
    const uint8_t *info_p = NULL;
    for (size_t i = 0; i + 5 < trailer_len; i++) {
        if (memcmp(trailer_pos + i, info_key, 5) == 0) { info_p = trailer_pos + i + 5; break; }
    }

    if (!info_p) {
        extract_info_key(trailer_pos, trailer_len, "Title",        "Title",    out);
        extract_info_key(trailer_pos, trailer_len, "Author",       "Author",   out);
        extract_info_key(trailer_pos, trailer_len, "Subject",      "Subject",  out);
        extract_info_key(trailer_pos, trailer_len, "Keywords",     "Keywords", out);
        extract_info_key(trailer_pos, trailer_len, "Creator",      "Creator",  out);
        extract_info_key(trailer_pos, trailer_len, "Producer",     "Producer", out);
        extract_info_key(trailer_pos, trailer_len, "CreationDate", "Creation Date", out);
        extract_info_key(trailer_pos, trailer_len, "ModDate",      "Mod Date", out);
        goto count_pages;
    }

    /* Parse "OBJ_NUM GEN_NUM R" */
    while (info_p < buf + size && (*info_p == ' ' || *info_p == '\t')) info_p++;
    long obj_num = parse_long(info_p, buf + size);
    if (obj_num <= 0) goto count_pages;

    /* Search for "<obj_num> <gen> obj" in the file */
    {
        char obj_marker[32];
        snprintf(obj_marker, sizeof(obj_marker), "%ld ", obj_num);
        size_t omlen = strlen(obj_marker);
        const uint8_t *obj_pos = NULL;
        for (size_t i = 0; i + omlen + 4 <= size; i++) {
            if (memcmp(buf + i, obj_marker, omlen) == 0) {
                /* Verify it ends with " obj" */
                const uint8_t *p2 = buf + i + omlen;
                while (p2 < buf + size && *p2 >= '0' && *p2 <= '9') p2++;
                while (p2 < buf + size && (*p2 == ' ' || *p2 == '\t')) p2++;
                if (p2 + 3 <= buf + size && memcmp(p2, "obj", 3) == 0) {
                    obj_pos = p2 + 3;
                    break;
                }
            }
        }

        if (obj_pos) {
            size_t obj_region_len = (size_t)(buf + size - obj_pos);
            if (obj_region_len > 4096) obj_region_len = 4096;
            extract_info_key(obj_pos, obj_region_len, "Title",        "Title",    out);
            extract_info_key(obj_pos, obj_region_len, "Author",       "Author",   out);
            extract_info_key(obj_pos, obj_region_len, "Subject",      "Subject",  out);
            extract_info_key(obj_pos, obj_region_len, "Keywords",     "Keywords", out);
            extract_info_key(obj_pos, obj_region_len, "Creator",      "Creator",  out);
            extract_info_key(obj_pos, obj_region_len, "Producer",     "Producer", out);
            extract_info_key(obj_pos, obj_region_len, "CreationDate", "Creation Date", out);
            extract_info_key(obj_pos, obj_region_len, "ModDate",      "Mod Date", out);
        }
    }

count_pages:
    /* Count /Count value under /Pages — quick scan */
    for (size_t i = 0; i + 10 < size; i++) {
        if (memcmp(buf + i, "/Type/Pages", 11) == 0 ||
            (memcmp(buf + i, "/Type /Pages", 12) == 0)) {
            /* Find /Count near here */
            size_t region_start = i;
            size_t region_end   = i + 512 < size ? i + 512 : size;
            for (size_t j = region_start; j + 6 < region_end; j++) {
                if (memcmp(buf + j, "/Count", 6) == 0) {
                    const uint8_t *p = buf + j + 6;
                    while (p < buf + region_end && (*p == ' ' || *p == '\t')) p++;
                    long pages = parse_long(p, buf + region_end);
                    if (pages > 0) metadata_addf(out, "Page Count", "%ld", pages);
                    goto done;
                }
            }
        }
    }

done:
    file_io_munmap(buf, size);
    return 0;
}
