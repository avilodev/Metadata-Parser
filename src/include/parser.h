#ifndef PARSER_H
#define PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

#define PARSER_MAGIC_PEEK_BYTES 2048

typedef bool (*parser_matches_fn)(const uint8_t *buf, size_t len);
typedef int  (*parser_parse_fn)  (const char *path, metadata_list *out);

typedef struct file_parser {
	const char       *name;
	parser_matches_fn matches;
	parser_parse_fn   parse;
} file_parser;

int parser_dispatch(const char *path,
					metadata_list *out,
					const char **parser_name_out);

#endif /* PARSER_H */
