#include "parsers/pe.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "file_io.h"

static uint16_t le16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t le64(const uint8_t *p) {
    return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32);
}

bool pe_matches(const uint8_t *buf, size_t len) {
    return len >= 2 && buf[0] == 'M' && buf[1] == 'Z';
}

static const char *machine_str(uint16_t m) {
    switch (m) {
        case 0x0000: return "Unknown";
        case 0x014C: return "x86 (i386)";
        case 0x0200: return "IA-64";
        case 0x8664: return "x86_64 (AMD64)";
        case 0x01C0: return "ARM (Thumb-2 LE)";
        case 0xAA64: return "ARM64";
        case 0x01C4: return "ARM Thumb-2";
        case 0x0EBC: return "EFI byte code";
        case 0x5032: return "RISC-V 32-bit";
        case 0x5064: return "RISC-V 64-bit";
        case 0x0166: return "MIPS little-endian";
        case 0x0169: return "MIPS little-endian WCE v2";
    }
    return "unknown";
}

static const char *subsystem_str(uint16_t s) {
    switch (s) {
        case 0:  return "Unknown";
        case 1:  return "Native";
        case 2:  return "Windows GUI";
        case 3:  return "Windows Console";
        case 5:  return "OS/2 Console";
        case 7:  return "POSIX Console";
        case 9:  return "Windows CE GUI";
        case 10: return "EFI Application";
        case 11: return "EFI Boot Service Driver";
        case 12: return "EFI Runtime Driver";
        case 13: return "EFI ROM Image";
        case 14: return "Xbox";
        case 16: return "Windows Boot Application";
    }
    return "unknown";
}

static void decode_dll_chars(uint16_t dc, MetadataList *out) {
    static const struct { uint16_t bit; const char *name; } FLAGS[] = {
        {0x0020, "High Entropy VA"},
        {0x0040, "ASLR (Dynamic Base)"},
        {0x0080, "Force Integrity"},
        {0x0100, "NX Compatible (DEP)"},
        {0x0200, "No Isolation"},
        {0x0400, "No SEH"},
        {0x0800, "No Bind"},
        {0x1000, "App Container"},
        {0x2000, "WDM Driver"},
        {0x4000, "Control Flow Guard"},
        {0x8000, "Terminal Server Aware"},
        {0, NULL},
    };
    char buf[256] = {0}; size_t pos = 0;
    for (int i = 0; FLAGS[i].name && pos + 32 < sizeof(buf); i++) {
        if (dc & FLAGS[i].bit) {
            int w = snprintf(buf + pos, sizeof(buf) - pos, "%s%s",
                             pos ? ", " : "", FLAGS[i].name);
            if (w > 0) pos += (size_t)w;
        }
    }
    if (pos) metadata_add(out, "Security Features", buf);
}

static void decode_char_flags(uint16_t cf, MetadataList *out) {
    char buf[128] = {0}; size_t pos = 0;
    static const struct { uint16_t bit; const char *name; } FLAGS[] = {
        {0x0002,"Executable"},{0x2000,"DLL"},{0x0020,"Large Address Aware"},
        {0x0200,"Debug Stripped"},{0x1000,"System File"},{0x4000,"Uniprocessor Only"},
        {0, NULL},
    };
    for (int i = 0; FLAGS[i].name && pos + 32 < sizeof(buf); i++) {
        if (cf & FLAGS[i].bit) {
            int w = snprintf(buf + pos, sizeof(buf) - pos, "%s%s", pos ? ", " : "", FLAGS[i].name);
            if (w > 0) pos += (size_t)w;
        }
    }
    if (pos) metadata_add(out, "Characteristics", buf);
}

/* Convert section RVA to file offset */
static uint32_t rva_to_foff(const uint8_t *buf, size_t size,
                             uint32_t sec_off, uint16_t nsecs, uint32_t rva) {
    for (uint16_t i = 0; i < nsecs; i++) {
        if (sec_off + 40u * (i + 1) > size) break;
        const uint8_t *s = buf + sec_off + 40u * i;
        uint32_t vaddr  = le32(s + 12);
        uint32_t vsize  = le32(s + 8);
        uint32_t rawoff = le32(s + 20);
        if (rva >= vaddr && rva < vaddr + (vsize ? vsize : le32(s + 16))) {
            return rawoff + (rva - vaddr);
        }
    }
    return 0;
}

static void parse_imports(const uint8_t *buf, size_t size,
                          uint32_t import_rva, uint16_t nsecs,
                          uint32_t sec_off, MetadataList *out) {
    uint32_t foff = rva_to_foff(buf, size, sec_off, nsecs, import_rva);
    if (foff == 0 || foff + 20 > size) return;

    uint32_t dll_count = 0;
    /* Each IMAGE_IMPORT_DESCRIPTOR is 20 bytes; sentinel is all zeros */
    while (foff + 20 <= size && dll_count < 64) {
        uint32_t orig_thunk = le32(buf + foff);
        uint32_t name_rva   = le32(buf + foff + 12);
        uint32_t thunk      = le32(buf + foff + 16);
        if (orig_thunk == 0 && name_rva == 0 && thunk == 0) break;

        uint32_t name_foff = rva_to_foff(buf, size, sec_off, nsecs, name_rva);
        if (name_foff && name_foff < size) {
            size_t   max_len = size - name_foff;
            size_t   nlen    = strnlen((const char *)(buf + name_foff),
                                       max_len < 256 ? max_len : 256);
            if (nlen > 0 && nlen < 256) {
                char key[32]; snprintf(key, sizeof(key), "Import[%u]", dll_count++);
                char val[260]; memcpy(val, buf + name_foff, nlen); val[nlen] = 0;
                metadata_add(out, key, val);
            }
        }
        foff += 20;
    }
    metadata_addf(out, "Import Count", "%u DLLs", dll_count);
}

int pe_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 64 || !pe_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "PE (Portable Executable)");
    metadata_addf(out, "File Size", "%zu bytes", size);

    uint32_t pe_off = le32(buf + 0x3C);
    if (pe_off > size - 24 ||
        buf[pe_off] != 'P' || buf[pe_off+1] != 'E' ||
        buf[pe_off+2] != 0 || buf[pe_off+3] != 0) {
        metadata_add(out, "Note", "DOS stub found but PE signature missing");
        file_io_munmap(buf, size);
        return 0;
    }

    /* COFF header at pe_off + 4 */
    const uint8_t *coff = buf + pe_off + 4;
    if (pe_off + 24 > size) { file_io_munmap(buf, size); return 0; }

    uint16_t machine      = le16(coff);
    uint16_t num_sections = le16(coff + 2);
    uint32_t timestamp    = le32(coff + 4);
    uint16_t opt_hdr_size = le16(coff + 16);
    uint16_t coff_chars   = le16(coff + 18);

    metadata_add (out, "Machine",    machine_str(machine));
    metadata_addf(out, "Sections",   "%u", num_sections);
    decode_char_flags(coff_chars, out);

    if (timestamp != 0) {
        time_t   ts = (time_t)timestamp;
        struct tm tm_val;
        gmtime_r(&ts, &tm_val);
        char tbuf[32];
        strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M:%S UTC", &tm_val);
        metadata_add(out, "Build Timestamp", tbuf);
        if (timestamp == 0 || timestamp == 0xFFFFFFFF)
            metadata_add(out, "Timestamp Note", "zeroed (reproducible build)");
    }

    /* Optional header at pe_off + 24 */
    uint32_t oh_off = pe_off + 24;
    if (oh_off + opt_hdr_size > size || opt_hdr_size < 2) {
        file_io_munmap(buf, size);
        return 0;
    }

    const uint8_t *oh = buf + oh_off;
    uint16_t oh_magic = le16(oh);
    bool is64 = (oh_magic == 0x020B);

    const char *type_str = (oh_magic == 0x010B) ? "PE32"
                         : (oh_magic == 0x020B) ? "PE32+ (64-bit)"
                         : (oh_magic == 0x0107) ? "ROM image" : "unknown";
    metadata_add(out, "PE Type", type_str);
    metadata_addf(out, "Linker Version", "%u.%u", oh[2], oh[3]);

    uint32_t ep = le32(oh + 16);
    metadata_addf(out, "Entry Point RVA", "0x%08x", ep);

    if (is64) {
        metadata_addf(out, "Image Base", "0x%016" PRIx64, le64(oh + 24));
    } else if (opt_hdr_size >= 32) {
        metadata_addf(out, "Image Base", "0x%08x", le32(oh + 28));
    }

    if (opt_hdr_size >= 72) {
        uint16_t subsystem  = le16(oh + 68);
        uint16_t dll_chars  = le16(oh + 70);
        metadata_add(out, "Subsystem", subsystem_str(subsystem));
        decode_dll_chars(dll_chars, out);
    }

    if (is64 && opt_hdr_size >= 112) {
        uint16_t maj_os = le16(oh + 40);
        uint16_t min_os = le16(oh + 42);
        uint16_t maj_ss = le16(oh + 48);
        uint16_t min_ss = le16(oh + 50);
        metadata_addf(out, "Required OS Version",        "%u.%u", maj_os, min_os);
        metadata_addf(out, "Required Subsystem Version", "%u.%u", maj_ss, min_ss);
    } else if (!is64 && opt_hdr_size >= 96) {
        uint16_t maj_os = le16(oh + 40);
        uint16_t min_os = le16(oh + 42);
        uint16_t maj_ss = le16(oh + 48);
        uint16_t min_ss = le16(oh + 50);
        metadata_addf(out, "Required OS Version",        "%u.%u", maj_os, min_os);
        metadata_addf(out, "Required Subsystem Version", "%u.%u", maj_ss, min_ss);
    }

    /* Data directories */
    uint32_t dd_off   = oh_off + (is64 ? 112u : 96u);
    uint32_t num_dirs = (opt_hdr_size >= (is64 ? 116u : 100u))
                        ? le32(oh + (is64 ? 108u : 92u)) : 0;

    /* Security directory (Authenticode) */
    if (num_dirs >= 5 && dd_off + 4 * 8 + 8 <= oh_off + opt_hdr_size) {
        uint32_t sec_rva  = le32(buf + dd_off + 4 * 8);
        uint32_t sec_size = le32(buf + dd_off + 4 * 8 + 4);
        metadata_add(out, "Authenticode Signature", (sec_rva || sec_size) ? "present" : "absent");
    }

    /* .NET CLR directory */
    if (num_dirs >= 15 && dd_off + 14 * 8 + 8 <= oh_off + opt_hdr_size) {
        uint32_t clr_rva  = le32(buf + dd_off + 14 * 8);
        uint32_t clr_size = le32(buf + dd_off + 14 * 8 + 4);
        if (clr_rva || clr_size) metadata_add(out, "CLR/.NET", "yes");
    }

    /* Section headers */
    uint32_t sec_hdr_off = oh_off + opt_hdr_size;
    if (num_sections > 0 && sec_hdr_off + (uint32_t)num_sections * 40 <= size) {
        char section_list[512] = {0}; size_t spos = 0;
        for (uint16_t i = 0; i < num_sections && spos + 12 < sizeof(section_list); i++) {
            const uint8_t *sh = buf + sec_hdr_off + 40u * i;
            char sname[9] = {0}; memcpy(sname, sh, 8);
            int w = snprintf(section_list + spos, sizeof(section_list) - spos,
                             "%s%s", spos ? " " : "", sname);
            if (w > 0) spos += (size_t)w;
        }
        metadata_add(out, "Sections", section_list);
    }

    /* Import table */
    if (num_dirs >= 2 && dd_off + 8 + 8 <= oh_off + opt_hdr_size) {
        uint32_t import_rva = le32(buf + dd_off + 8);
        if (import_rva)
            parse_imports(buf, size, import_rva, num_sections, sec_hdr_off, out);
    }

    /* TODO: parse .rsrc section for VERSION_INFO resource (company, product, file version)
     *       walk IMAGE_RESOURCE_DIRECTORY → find RT_VERSION (16) entry
     *       decode VS_VERSIONINFO / StringFileInfo / StringTable */

    file_io_munmap(buf, size);
    return 0;
}
