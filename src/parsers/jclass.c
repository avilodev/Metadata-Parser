#include "parsers/jclass.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "file_io.h"

bool jclass_matches(const uint8_t *buf, size_t len) {
    return len >= 4 && buf[0] == 0xCA && buf[1] == 0xFE
                    && buf[2] == 0xBA && buf[3] == 0xBE;
}

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static const char *java_version(uint16_t major) {
    switch (major) {
        case 45: return "1.0 / 1.1";
        case 46: return "1.2";
        case 47: return "1.3";
        case 48: return "1.4";
        case 49: return "5";
        case 50: return "6";
        case 51: return "7";
        case 52: return "8";
        case 53: return "9";
        case 54: return "10";
        case 55: return "11";
        case 56: return "12";
        case 57: return "13";
        case 58: return "14";
        case 59: return "15";
        case 60: return "16";
        case 61: return "17";
        case 62: return "18";
        case 63: return "19";
        case 64: return "20";
        case 65: return "21";
        case 66: return "22";
        case 67: return "23";
        case 68: return "24";
    }
    return "unknown";
}

static void decode_access_flags(uint16_t flags, char *buf, size_t n) {
    static const struct { uint16_t bit; const char *name; } F[] = {
        {0x0001,"public"},{0x0010,"final"},{0x0020,"super"},
        {0x0200,"interface"},{0x0400,"abstract"},{0x1000,"synthetic"},
        {0x2000,"annotation"},{0x4000,"enum"},{0x8000,"module"},
        {0, NULL},
    };
    size_t pos = 0;
    for (int i = 0; F[i].name && pos + 20 < n; i++) {
        if (flags & F[i].bit) {
            int w = snprintf(buf + pos, n - pos, "%s%s", pos ? " " : "", F[i].name);
            if (w > 0) pos += (size_t)w;
        }
    }
    if (pos == 0) snprintf(buf, n, "(none)");
}

/* Walk the constant pool to find the class name at the given index. */
static const char *find_class_name(const uint8_t *buf, size_t size,
                                   uint16_t cp_count, size_t cp_start,
                                   uint16_t this_class, char *namebuf, size_t namelen) {
    /* Build an offset table for each constant pool slot. */
    size_t off = cp_start;
    size_t *offsets = NULL;
    /* Avoid large allocations; cap at reasonable size */
    if (cp_count > 4096) return NULL;
    offsets = (size_t *)malloc(cp_count * sizeof(size_t));
    if (!offsets) return NULL;

    for (uint16_t i = 1; i < cp_count && off < size; i++) {
        offsets[i] = off;
        uint8_t tag = buf[off++];
        switch (tag) {
            case 1: { /* Utf8 */
                if (off + 2 > size) goto bail;
                uint16_t slen = be16(buf + off);
                off += 2 + slen;
            } break;
            case 3: case 4: off += 4; break;     /* Integer, Float */
            case 5: case 6: off += 8; i++; break; /* Long, Double — occupies 2 slots */
            case 7: case 8: off += 2; break;      /* Class, String ref */
            case 9: case 10: case 11: off += 4; break; /* Fieldref, Methodref, InterfaceMethodref */
            case 12: off += 4; break;              /* NameAndType */
            case 15: off += 3; break;              /* MethodHandle */
            case 16: off += 2; break;              /* MethodType */
            case 17: case 18: off += 4; break;     /* Dynamic, InvokeDynamic */
            case 19: case 20: off += 2; break;     /* Module, Package */
            default: goto bail;
        }
    }

    /* this_class is a Class entry (tag 7) whose name_index points to a Utf8 */
    if (this_class == 0 || this_class >= cp_count) goto bail;
    size_t class_off = offsets[this_class];
    if (class_off + 3 > size || buf[class_off] != 7) goto bail;
    uint16_t name_idx = be16(buf + class_off + 1);
    if (name_idx == 0 || name_idx >= cp_count) goto bail;
    size_t name_off = offsets[name_idx];
    if (name_off + 3 > size || buf[name_off] != 1) goto bail;
    uint16_t slen = be16(buf + name_off + 1);
    if (name_off + 3 + slen > size) goto bail;
    size_t copy = slen < namelen - 1 ? slen : namelen - 1;
    memcpy(namebuf, buf + name_off + 3, copy);
    namebuf[copy] = 0;
    /* Replace '/' path separators with '.' for canonical class name */
    for (size_t j = 0; j < copy; j++) if (namebuf[j] == '/') namebuf[j] = '.';
    free(offsets);
    return namebuf;
bail:
    free(offsets);
    return NULL;
}

int jclass_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 10 || !jclass_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "Java Class");
    metadata_addf(out, "File Size", "%zu bytes", size);

    uint16_t minor   = be16(buf + 4);
    uint16_t major   = be16(buf + 6);
    uint16_t cp_count= be16(buf + 8); /* actual pool size = cp_count - 1 */

    metadata_addf(out, "Class File Version", "%u.%u", major, minor);
    metadata_addf(out, "Minimum Java",       "%s", java_version(major));
    metadata_addf(out, "Constant Pool Size", "%u entries", cp_count - 1);

    /* Access flags and class name sit after the constant pool */
    size_t cp_start = 10;
    size_t off = cp_start;
    for (uint16_t i = 1; i < cp_count && off < size; i++) {
        uint8_t tag = buf[off++];
        switch (tag) {
            case 1:  { uint16_t l = be16(buf + off); off += 2 + l; } break;
            case 3: case 4:  off += 4;      break;
            case 5: case 6:  off += 8; i++; break;
            case 7: case 8:  off += 2;      break;
            case 9: case 10: case 11: off += 4; break;
            case 12: off += 4; break;
            case 15: off += 3; break;
            case 16: off += 2; break;
            case 17: case 18: off += 4; break;
            case 19: case 20: off += 2; break;
            default: goto done;
        }
    }

    if (off + 6 <= size) {
        uint16_t access_flags = be16(buf + off);
        uint16_t this_class   = be16(buf + off + 2);

        char flags_str[128] = {0};
        decode_access_flags(access_flags, flags_str, sizeof(flags_str));
        metadata_add (out, "Access Flags", flags_str);
        metadata_addf(out, "Access Flags (raw)", "0x%04x", access_flags);

        char namebuf[512] = {0};
        const char *cls = find_class_name(buf, size, cp_count, cp_start,
                                          this_class, namebuf, sizeof(namebuf));
        if (cls) metadata_add(out, "Class Name", cls);
    }

done:
    file_io_munmap(buf, size);
    return 0;
}
