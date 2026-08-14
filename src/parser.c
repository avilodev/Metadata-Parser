#include "parser.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "file_io.h"
#include "log.h"
#include "registry.h"
#include "scan.h"

int parser_dispatch(const char *path,
                    MetadataList *out,
                    const char **parser_name_out) {
    size_t   size = 0;
    uint8_t *map  = file_io_mmap(path, &size);

    uint8_t        fallback[PARSER_MAGIC_PEEK_BYTES] = {0};
    const uint8_t *head    = map;
    size_t         headlen = size;

    if (!map) {
        ssize_t n = file_io_peek(path, fallback, sizeof(fallback));
        if (n < 0) {
            int saved = errno;
            scan_fileinfo(path, out);
            if (out->count > 0) {
                log_warnf("cannot read '%s': %s", path, strerror(saved));
                if (parser_name_out) *parser_name_out = "UNKNOWN";
                return 0;
            }
            log_errorf("cannot open '%s': %s", path, strerror(saved));
            if (parser_name_out) *parser_name_out = "ERROR";
            return -1;
        }
        head    = fallback;
        headlen = (size_t)n;
    }

    const FileParser *match = NULL;
    for (size_t i = 0; i < registry_count(); i++) {
        const FileParser *p = registry_get(i);
        if (p && p->matches && p->matches(head, headlen)) {
            match = p;
            break;
        }
    }

    int rc = 1;
    if (match) {
        if (parser_name_out) *parser_name_out = match->name;
        rc = match->parse(path, out);
    } else {
        if (parser_name_out) *parser_name_out = "UNKNOWN";

        char magic[16];
        size_t shown = headlen < 4 ? headlen : 4;
        size_t w = 0;
        for (size_t i = 0; i < shown; i++) {
            w += (size_t)snprintf(magic + w, sizeof(magic) - w,
                                  i ? " %02x" : "%02x", head[i]);
        }
        magic[w] = 0;
        log_warnf("no parser matched for '%s' (magic: %s)",
                  path, shown ? magic : "empty");
    }

    if (map) {
        scan_embedded(map, size, out);
        file_io_munmap(map, size);
    }
    scan_fileinfo(path, out);

    return out->count > 0 ? 0 : rc;
}
