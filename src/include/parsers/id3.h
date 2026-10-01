#ifndef PARSERS_ID3_H
#define PARSERS_ID3_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

uint32_t id3_synchsafe(const uint8_t *p);

bool id3v2_looks_valid(const uint8_t *p, size_t len);

void id3v2_parse(const uint8_t *buf, size_t size, metadata_list *out);

void id3v1_parse(const uint8_t *tag, metadata_list *out);

#endif /* PARSERS_ID3_H */
