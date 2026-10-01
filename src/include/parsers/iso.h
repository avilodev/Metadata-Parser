#ifndef PARSERS_ISO_H
#define PARSERS_ISO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool iso9660_matches(const uint8_t *buf, size_t len);
int  iso9660_parse(const char *path, metadata_list *out);

#endif /* PARSERS_ISO_H */
