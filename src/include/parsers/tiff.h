#ifndef PARSERS_TIFF_H
#define PARSERS_TIFF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool tiff_matches(const uint8_t *buf, size_t len);
int  tiff_parse(const char *path, metadata_list *out);

#endif /* PARSERS_TIFF_H */
