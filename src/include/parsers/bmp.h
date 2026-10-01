#ifndef PARSERS_BMP_H
#define PARSERS_BMP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool bmp_matches(const uint8_t *buf, size_t len);
int  bmp_parse(const char *path, metadata_list *out);

#endif /* PARSERS_BMP_H */
