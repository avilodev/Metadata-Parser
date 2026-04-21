#ifndef PARSERS_EXIF_H
#define PARSERS_EXIF_H

#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

/* Parse a TIFF/EXIF block. `tiff` points at the TIFF header
 * ("II\x2A\x00" or "MM\x00\x2A"), `len` is the number of bytes
 * readable from that pointer. Returns 0 on success, -1 on malformed. */
int exif_parse_tiff(const uint8_t *tiff, size_t len, MetadataList *out);

#endif
