#ifndef PARSERS_ICC_H
#define PARSERS_ICC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool icc_looks_valid(const uint8_t *p, size_t len);

void icc_parse(const uint8_t *p, size_t len, MetadataList *out);

#endif
