#include "parser.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "file_io.h"
#include "log.h"
#include "registry.h"

int parser_dispatch(const char *path,
                    MetadataList *out,
                    const char **parser_name_out) {
    uint8_t header[PARSER_MAGIC_PEEK_BYTES] = {0};
    ssize_t n = file_io_peek(path, header, sizeof(header));
    if (n < 0) {
        log_errorf("cannot open '%s': %s", path, strerror(errno));
        if (parser_name_out) *parser_name_out = "ERROR";
        return -1;
    }

    size_t nbytes = (size_t)n;
    for (size_t i = 0; i < registry_count(); i++) {
        const FileParser *p = registry_get(i);
        if (p && p->matches && p->matches(header, nbytes)) {
            if (parser_name_out) *parser_name_out = p->name;
            return p->parse(path, out);
        }
    }

    if (parser_name_out) *parser_name_out = "UNKNOWN";
    log_warnf("no parser matched for '%s' (magic: %02x %02x %02x %02x)",
              path, header[0], header[1], header[2], header[3]);
    return 1;
}
