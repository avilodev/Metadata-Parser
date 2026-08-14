#ifndef PARSER_H
#define PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

#define PARSER_MAGIC_PEEK_BYTES 2048

typedef bool (*parser_matches_fn)(const uint8_t *buf, size_t len);
typedef int  (*parser_parse_fn)  (const char *path, MetadataList *out);

typedef struct FileParser {
    const char       *name;
    parser_matches_fn matches;
    parser_parse_fn   parse;
} FileParser;

int parser_dispatch(const char *path,
                    MetadataList *out,
                    const char **parser_name_out);

#endif
