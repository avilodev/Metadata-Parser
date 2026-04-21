#ifndef PARSERS_JPEG_H
#define PARSERS_JPEG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool jpeg_matches(const uint8_t *buf, size_t len);
int  jpeg_parse(const char *path, MetadataList *out);

#endif
