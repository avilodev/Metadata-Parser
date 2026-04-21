#include "parsers/elf.h"

#include <inttypes.h>
#include <string.h>

#include "file_io.h"

bool elf_matches(const uint8_t *buf, size_t len) {
    return len >= 4 && buf[0] == 0x7F && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F';
}

static const char *ei_class_str(uint8_t c) {
    return c == 1 ? "ELF32" : c == 2 ? "ELF64" : "invalid";
}

static const char *ei_data_str(uint8_t d) {
    return d == 1 ? "little-endian" : d == 2 ? "big-endian" : "invalid";
}

static const char *ei_osabi_str(uint8_t o) {
    switch (o) {
        case 0:   return "System V";
        case 1:   return "HP-UX";
        case 2:   return "NetBSD";
        case 3:   return "Linux";
        case 6:   return "Solaris";
        case 7:   return "AIX";
        case 8:   return "IRIX";
        case 9:   return "FreeBSD";
        case 12:  return "OpenBSD";
        case 0x61: return "ARM EABI";
        default:  return "other";
    }
}

static const char *e_type_str(uint16_t t) {
    switch (t) {
        case 0: return "NONE";
        case 1: return "REL (relocatable)";
        case 2: return "EXEC (executable)";
        case 3: return "DYN (shared object / PIE)";
        case 4: return "CORE";
        default: return "other";
    }
}

static const char *e_machine_str(uint16_t m) {
    switch (m) {
        case 0:   return "None";
        case 3:   return "x86 (i386)";
        case 8:   return "MIPS";
        case 20:  return "PowerPC";
        case 21:  return "PowerPC64";
        case 40:  return "ARM";
        case 50:  return "IA-64";
        case 62:  return "x86_64";
        case 183: return "AArch64";
        case 243: return "RISC-V";
        default:  return "other";
    }
}

static uint16_t rd16(const uint8_t *p, bool le) {
    return le ? (uint16_t)(p[0] | ((uint16_t)p[1] << 8))
              : (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t rd32(const uint8_t *p, bool le) {
    return le ? ((uint32_t)p[0]        | ((uint32_t)p[1] << 8)  |
                 ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24))
              : (((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                 ((uint32_t)p[2] << 8)  |  (uint32_t)p[3]);
}

static uint64_t rd64(const uint8_t *p, bool le) {
    uint64_t v = 0;
    if (le) {
        for (int i = 0; i < 8; i++) v |= (uint64_t)p[i] << (i * 8);
    } else {
        for (int i = 0; i < 8; i++) v |= (uint64_t)p[i] << ((7 - i) * 8);
    }
    return v;
}

int elf_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 24 || !elf_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "ELF");
    metadata_addf(out, "File Size", "%zu bytes", size);

    uint8_t ei_class  = buf[4];
    uint8_t ei_data   = buf[5];
    uint8_t ei_ver    = buf[6];
    uint8_t ei_osabi  = buf[7];
    uint8_t ei_abiver = buf[8];

    metadata_add (out, "Class",         ei_class_str(ei_class));
    metadata_add (out, "Data Encoding", ei_data_str(ei_data));
    metadata_addf(out, "ELF Version",   "%u", ei_ver);
    metadata_add (out, "OS/ABI",        ei_osabi_str(ei_osabi));
    metadata_addf(out, "ABI Version",   "%u", ei_abiver);

    bool le   = (ei_data  == 1);
    bool is64 = (ei_class == 2);

    if (size < (is64 ? 64u : 52u)) {
        file_io_munmap(buf, size);
        return 0;
    }

    uint16_t e_type    = rd16(buf + 16, le);
    uint16_t e_machine = rd16(buf + 18, le);
    uint32_t e_version = rd32(buf + 20, le);

    metadata_add (out, "Object Type", e_type_str(e_type));
    metadata_add (out, "Machine",     e_machine_str(e_machine));
    metadata_addf(out, "File Version","%u", e_version);

    if (is64) {
        uint64_t e_entry = rd64(buf + 24, le);
        uint64_t e_phoff = rd64(buf + 32, le);
        uint64_t e_shoff = rd64(buf + 40, le);
        uint32_t e_flags = rd32(buf + 48, le);
        uint16_t e_phnum = rd16(buf + 56, le);
        uint16_t e_shnum = rd16(buf + 60, le);

        metadata_addf(out, "Entry Point",      "0x%016" PRIx64, e_entry);
        metadata_addf(out, "Program Hdr Off",  "0x%" PRIx64,    e_phoff);
        metadata_addf(out, "Section Hdr Off",  "0x%" PRIx64,    e_shoff);
        metadata_addf(out, "Flags",            "0x%08x",        e_flags);
        metadata_addf(out, "Program Hdr Count","%u",            e_phnum);
        metadata_addf(out, "Section Hdr Count","%u",            e_shnum);
    } else {
        uint32_t e_entry = rd32(buf + 24, le);
        uint32_t e_phoff = rd32(buf + 28, le);
        uint32_t e_shoff = rd32(buf + 32, le);
        uint32_t e_flags = rd32(buf + 36, le);
        uint16_t e_phnum = rd16(buf + 44, le);
        uint16_t e_shnum = rd16(buf + 48, le);

        metadata_addf(out, "Entry Point",      "0x%08x", e_entry);
        metadata_addf(out, "Program Hdr Off",  "0x%x",   e_phoff);
        metadata_addf(out, "Section Hdr Off",  "0x%x",   e_shoff);
        metadata_addf(out, "Flags",            "0x%08x", e_flags);
        metadata_addf(out, "Program Hdr Count","%u",     e_phnum);
        metadata_addf(out, "Section Hdr Count","%u",     e_shnum);
    }

    /* TODO: walk program headers — identify PT_INTERP (dynamic linker path)
     *       and PT_DYNAMIC (then follow DT_NEEDED for shared lib deps).
     * TODO: walk section headers, resolve names via .shstrtab.
     * TODO: extract build-id from .note.gnu.build-id.
     * TODO: report whether stripped (no .symtab section). */

    file_io_munmap(buf, size);
    return 0;
}
