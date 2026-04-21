#ifndef PARSERS_FLAC_H
#define PARSERS_FLAC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool flac_matches(const uint8_t *buf, size_t len);
int  flac_parse(const char *path, MetadataList *out);

#endif
