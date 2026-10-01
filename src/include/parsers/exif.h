#ifndef PARSERS_EXIF_H
#define PARSERS_EXIF_H

#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

int exif_parse_tiff(const uint8_t *tiff, size_t len, metadata_list *out);

#endif /* PARSERS_EXIF_H */
