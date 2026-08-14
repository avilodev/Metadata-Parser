#ifndef PARSERS_XMP_H
#define PARSERS_XMP_H

#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

void xmp_parse(const uint8_t *p, size_t len, MetadataList *out);

#endif
