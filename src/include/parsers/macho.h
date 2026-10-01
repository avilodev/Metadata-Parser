#ifndef PARSERS_MACHO_H
#define PARSERS_MACHO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool macho_matches(const uint8_t *buf, size_t len);
int  macho_parse(const char *path, metadata_list *out);

#endif /* PARSERS_MACHO_H */
