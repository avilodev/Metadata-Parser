#ifndef PARSERS_WEBP_H
#define PARSERS_WEBP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool webp_matches(const uint8_t *buf, size_t len);
int  webp_parse(const char *path, metadata_list *out);

#endif /* PARSERS_WEBP_H */
