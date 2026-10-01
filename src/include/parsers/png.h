#ifndef PARSERS_PNG_H
#define PARSERS_PNG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool png_matches(const uint8_t *buf, size_t len);
int  png_parse(const char *path, metadata_list *out);

#endif /* PARSERS_PNG_H */
