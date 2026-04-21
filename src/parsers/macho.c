#include "parsers/macho.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "file_io.h"

#define MH_MAGIC    0xFEEDFACEU
#define MH_CIGAM    0xCEFAEDFEU
#define MH_MAGIC_64 0xFEEDFACFU
#define MH_CIGAM_64 0xCFFAEDFEU
#define FAT_MAGIC   0xCAFEBABEU
#define FAT_CIGAM   0xBEBAFECAU

bool macho_matches(const uint8_t *buf, size_t len) {
    if (len < 4) return false;
    uint32_t m = ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16)
               | ((uint32_t)buf[2] << 8)  |  (uint32_t)buf[3];
    return m == MH_MAGIC || m == MH_CIGAM || m == MH_MAGIC_64 || m == MH_CIGAM_64
        || m == FAT_MAGIC || m == FAT_CIGAM;
}

static uint32_t rd32be(const uint8_t *p) {
    return ((uint32_t)p[0] << 24)|((uint32_t)p[1] << 16)|((uint32_t)p[2] << 8)|p[3];
}
static uint32_t rd32le(const uint8_t *p) {
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}

static const char *cputype_str(uint32_t t) {
    uint32_t arch = t & 0x00FFFFFF;
    bool     is64 = (t & 0x01000000) != 0;
    switch (arch) {
        case 7:  return is64 ? "x86_64"   : "x86 (i386)";
        case 12: return is64 ? "ARM64"     : "ARM";
        case 18: return is64 ? "PowerPC64" : "PowerPC";
        case 16: return "MIPS";
        case 6:  return "MC68000";
        case 8:  return "MC98000";
        case 10: return "MC88000";
        case 11: return "HPPA";
        case 14: return "Sparc";
        case 15: return "I860";
    }
    return "unknown";
}

static const char *filetype_str(uint32_t t) {
    switch (t) {
        case 1:  return "Object";
        case 2:  return "Executable";
        case 3:  return "Fixed VM shared lib";
        case 4:  return "Core dump";
        case 5:  return "Preloaded executable";
        case 6:  return "Dylib";
        case 7:  return "Dynamic linker";
        case 8:  return "Bundle";
        case 9:  return "Dylib stub";
        case 10: return "dSYM companion";
        case 11: return "Kext bundle";
        case 12: return "File set";
    }
    return "unknown";
}

static const char *platform_str(uint32_t p) {
    switch (p) {
        case 1: return "macOS"; case 2: return "iOS"; case 3: return "tvOS";
        case 4: return "watchOS"; case 5: return "bridgeOS";
        case 6: return "Mac Catalyst"; case 7: return "iOS Simulator";
        case 8: return "tvOS Simulator"; case 9: return "watchOS Simulator";
    }
    return "unknown";
}

static void fmt_version(uint32_t v, char *buf, size_t n) {
    snprintf(buf, n, "%u.%u.%u", (v >> 16), (v >> 8) & 0xFF, v & 0xFF);
}

static void fmt_src_version(uint64_t v, char *buf, size_t n) {
    snprintf(buf, n, "%llu.%llu.%llu.%llu.%llu",
             (unsigned long long)((v >> 40) & 0xFFFFFF),
             (unsigned long long)((v >> 30) & 0x3FF),
             (unsigned long long)((v >> 20) & 0x3FF),
             (unsigned long long)((v >> 10) & 0x3FF),
             (unsigned long long)(v & 0x3FF));
}

static int parse_macho(const uint8_t *buf, size_t size,
                       MetadataList *out, const char *arch_prefix) {
    if (size < 4) return -1;
    uint32_t magic = rd32be(buf);
    bool le   = (magic == MH_CIGAM || magic == MH_CIGAM_64);
    bool is64 = (magic == MH_MAGIC_64 || magic == MH_CIGAM_64);

    uint32_t (*rd32)(const uint8_t *) = le ? rd32le : rd32be;

    if (size < (is64 ? 32u : 28u)) return -1;

    uint32_t cpu_type   = rd32(buf + 4);
    uint32_t cpu_subtype= rd32(buf + 8);
    uint32_t filetype   = rd32(buf + 12);
    uint32_t ncmds      = rd32(buf + 16);
    uint32_t sizeofcmds = rd32(buf + 20);
    uint32_t mh_flags   = rd32(buf + 24);

    char key[64];
    #define KEY(k) (arch_prefix[0] ? (snprintf(key, sizeof(key), "%s:%s", arch_prefix, k), key) : (k))

    metadata_add (out, KEY("Architecture"),   cputype_str(cpu_type));
    metadata_addf(out, KEY("CPU Subtype"),    "0x%08x", cpu_subtype);
    metadata_add (out, KEY("File Type"),      filetype_str(filetype));
    metadata_addf(out, KEY("Load Commands"),  "%u (%u bytes)", ncmds, sizeofcmds);
    metadata_addf(out, KEY("Flags"),          "0x%08x", mh_flags);
    if (mh_flags & 0x00200000) metadata_add(out, KEY("PIE"),  "yes");
    if (mh_flags & 0x00000004) metadata_add(out, KEY("Dyldlink"), "yes");

    /* Walk load commands */
    size_t off = is64 ? 32 : 28;
    uint32_t dll_count = 0;

    for (uint32_t ci = 0; ci < ncmds && off + 8 <= size; ci++) {
        uint32_t cmd     = rd32(buf + off);
        uint32_t cmdsize = rd32(buf + off + 4);
        if (cmdsize < 8 || off + cmdsize > size) break;

        switch (cmd) {
            case 0x21: { /* LC_UUID */
                if (cmdsize >= 24) {
                    const uint8_t *u = buf + off + 8;
                    char uuid[37];
                    snprintf(uuid, sizeof(uuid),
                             "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x"
                             "-%02x%02x%02x%02x%02x%02x",
                             u[0],u[1],u[2],u[3],u[4],u[5],u[6],u[7],
                             u[8],u[9],u[10],u[11],u[12],u[13],u[14],u[15]);
                    metadata_add(out, KEY("UUID"), uuid);
                }
            } break;
            case 0x2C: case 0x2D: case 0x30: case 0x25: { /* VERSION_MIN_* */
                if (cmdsize >= 16) {
                    char vbuf[32];
                    fmt_version(rd32(buf + off + 8), vbuf, sizeof(vbuf));
                    metadata_add(out, cmd == 0x2C ? KEY("Min macOS") :
                                      cmd == 0x2D ? KEY("Min iOS")   :
                                      cmd == 0x30 ? KEY("Min tvOS")  :
                                                    KEY("Min watchOS"), vbuf);
                }
            } break;
            case 0x32: { /* LC_BUILD_VERSION */
                if (cmdsize >= 24) {
                    uint32_t platform = rd32(buf + off + 8);
                    uint32_t minos    = rd32(buf + off + 12);
                    uint32_t sdk      = rd32(buf + off + 16);
                    char vbuf[32];
                    metadata_add (out, KEY("Platform"), platform_str(platform));
                    fmt_version(minos, vbuf, sizeof(vbuf));
                    metadata_add(out, KEY("Min OS Version"), vbuf);
                    fmt_version(sdk, vbuf, sizeof(vbuf));
                    metadata_add(out, KEY("SDK Version"), vbuf);
                }
            } break;
            case 0x34: { /* LC_SOURCE_VERSION */
                if (cmdsize >= 16) {
                    uint64_t sv = ((uint64_t)rd32(buf + off + 8) << 32)
                                | rd32(buf + off + 12);
                    char vbuf[48];
                    fmt_src_version(sv, vbuf, sizeof(vbuf));
                    metadata_add(out, KEY("Source Version"), vbuf);
                }
            } break;
            case 0x0C: case 0x80000018: case 0x80000019:
            case 0x8000001C: case 0x26: { /* LC_LOAD_DYLIB variants */
                if (cmdsize >= 24 && dll_count < 48) {
                    uint32_t name_off = rd32(buf + off + 8);
                    if (off + name_off < size) {
                        const char *name = (const char *)(buf + off + name_off);
                        size_t max_name = size - off - name_off;
                        size_t nlen = strnlen(name, max_name < 256 ? max_name : 256);
                        if (nlen > 0 && nlen < 256) {
                            char dkey[32];
                            if (arch_prefix[0])
                                snprintf(dkey, sizeof(dkey), "%s:Dylib[%u]", arch_prefix, dll_count++);
                            else
                                snprintf(dkey, sizeof(dkey), "Dylib[%u]", dll_count++);
                            char val[260]; memcpy(val, name, nlen); val[nlen] = 0;
                            metadata_add(out, dkey, val);
                        }
                    }
                }
            } break;
            case 0x24: /* LC_CODE_SIGNATURE */
                metadata_add(out, KEY("Code Signature"), "present");
                break;
            case 0x28: case 0x46: /* LC_ENCRYPTION_INFO / _64 */
                if (cmdsize >= 20) {
                    uint32_t crypt_id = rd32(buf + off + 16);
                    metadata_add(out, KEY("Encrypted"), crypt_id ? "yes" : "no");
                }
                break;
            case 0x80000028: { /* LC_MAIN */
                if (cmdsize >= 24) {
                    uint64_t ep;
                    if (le) ep = ((uint64_t)rd32le(buf+off+12) << 32) | rd32le(buf+off+8);
                    else    ep = ((uint64_t)rd32be(buf+off+8)  << 32) | rd32be(buf+off+12);
                    metadata_addf(out, KEY("Entry Point Offset"), "0x%" PRIx64, ep);
                }
            } break;
        }

        off += cmdsize;
    }

    #undef KEY
    return 0;
}

int macho_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 4 || !macho_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "Mach-O");
    metadata_addf(out, "File Size", "%zu bytes", size);

    uint32_t magic = rd32be(buf);

    if (magic == FAT_MAGIC || magic == FAT_CIGAM) {
        bool fat_le = (magic == FAT_CIGAM);
        uint32_t (*rd32)(const uint8_t *) = fat_le ? rd32le : rd32be;
        if (size < 8) { file_io_munmap(buf, size); return -1; }
        uint32_t narch = rd32(buf + 4);
        metadata_add (out, "Type",  "Fat (multi-architecture) binary");
        metadata_addf(out, "Arch Count", "%u", narch);
        if (narch > 16) narch = 16;
        for (uint32_t i = 0; i < narch && 8 + i * 20 + 20 <= size; i++) {
            const uint8_t *a   = buf + 8 + i * 20;
            uint32_t cputype   = rd32(a);
            uint32_t offset    = rd32(a + 8);
            uint32_t arch_size = rd32(a + 12);
            char arch_prefix[32];
            snprintf(arch_prefix, sizeof(arch_prefix), "Arch[%u]:%s",
                     i, cputype_str(cputype));
            if (offset + arch_size <= size)
                parse_macho(buf + offset, arch_size, out, arch_prefix);
        }
    } else {
        metadata_add(out, "Type", "Single-architecture binary");
        parse_macho(buf, size, out, "");
    }

    file_io_munmap(buf, size);
    return 0;
}
