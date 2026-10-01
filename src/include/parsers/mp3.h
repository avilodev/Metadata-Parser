#ifndef PARSERS_MP3_H
#define PARSERS_MP3_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool mp3_matches(const uint8_t *buf, size_t len);
int  mp3_parse(const char *path, metadata_list *out);

#endif /* PARSERS_MP3_H */
