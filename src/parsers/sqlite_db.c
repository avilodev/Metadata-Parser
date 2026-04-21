#include "parsers/sqlite_db.h"

#include <string.h>

#include "file_io.h"

static const uint8_t SQLITE_MAGIC[] = "SQLite format 3";

bool sqlite_db_matches(const uint8_t *buf, size_t len) {
    return len >= 16 && memcmp(buf, SQLITE_MAGIC, 16) == 0;
}

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8)  |  (uint32_t)p[3];
}

static const char *text_encoding(uint32_t v) {
    return v == 1 ? "UTF-8" : v == 2 ? "UTF-16LE" : v == 3 ? "UTF-16BE" : "unknown";
}
static const char *schema_format(uint32_t v) {
    switch (v) {
        case 1: return "1 (SQLite 3.0.0+)";
        case 2: return "2 (SQLite 3.1.3+ — ROWIDs in index)";
        case 3: return "3 (SQLite 3.1.4+ — large text)";
        case 4: return "4 (SQLite 3.3.0+ — DESC index)";
    }
    return "unknown";
}

int sqlite_db_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (size < 100 || !sqlite_db_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "SQLite Database");
    metadata_addf(out, "File Size", "%zu bytes", size);

    uint16_t page_size_raw = be16(buf + 16);
    uint32_t page_size     = (page_size_raw == 1) ? 65536 : page_size_raw;
    uint8_t  write_ver     = buf[18];
    uint8_t  read_ver      = buf[19];
    uint8_t  reserved_pp   = buf[20];
    uint32_t change_ctr    = be32(buf + 24);
    uint32_t page_count    = be32(buf + 28);
    uint32_t schema_cookie = be32(buf + 40);
    uint32_t schema_fmt    = be32(buf + 44);
    uint32_t encoding      = be32(buf + 56);
    uint32_t user_ver      = be32(buf + 60);
    uint32_t is_wal        = be32(buf + 64);
    uint32_t app_id        = be32(buf + 68);
    uint32_t ver_valid_for = be32(buf + 92);
    uint32_t sqlite_ver    = be32(buf + 96);

    if (page_count == 0 && page_size > 0)
        page_count = (uint32_t)(size / page_size);

    uint32_t sv_major = sqlite_ver / 1000000;
    uint32_t sv_minor = (sqlite_ver % 1000000) / 1000;
    uint32_t sv_patch = sqlite_ver % 1000;

    metadata_addf(out, "Page Size",        "%u bytes", page_size);
    metadata_addf(out, "Page Count",       "%u", page_count);
    metadata_addf(out, "Database Size",    "%llu bytes",
                  (unsigned long long)page_size * page_count);
    metadata_add (out, "Text Encoding",    text_encoding(encoding));
    metadata_add (out, "Schema Format",    schema_format(schema_fmt));
    metadata_addf(out, "Schema Cookie",    "%u", schema_cookie);
    metadata_addf(out, "Write Version",    "%u (%s)", write_ver,
                  write_ver == 1 ? "rollback journal" :
                  write_ver == 2 ? "WAL" : "unknown");
    metadata_addf(out, "Read Version",     "%u", read_ver);
    metadata_addf(out, "Reserved Bytes/Page", "%u", reserved_pp);
    metadata_addf(out, "Change Counter",   "%u", change_ctr);
    if (user_ver != 0)
        metadata_addf(out, "User Version", "%u", user_ver);
    if (app_id != 0)
        metadata_addf(out, "Application ID", "0x%08x", app_id);
    if (is_wal != 0)
        metadata_add(out, "WAL Mode", "yes");
    if (sqlite_ver != 0)
        metadata_addf(out, "SQLite Version", "%u.%u.%u (built with %u, valid-for change %u)",
                      sv_major, sv_minor, sv_patch, sqlite_ver, ver_valid_for);

    file_io_munmap(buf, size);
    return 0;
}
