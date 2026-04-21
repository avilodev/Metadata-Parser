#ifndef PARSERS_MP4_H
#define PARSERS_MP4_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool mp4_matches(const uint8_t *buf, size_t len);
int  mp4_parse(const char *path, MetadataList *out);

#endif
