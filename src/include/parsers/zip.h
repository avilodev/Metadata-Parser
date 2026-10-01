#ifndef PARSERS_ZIP_H
#define PARSERS_ZIP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool zip_matches(const uint8_t *buf, size_t len);
int  zip_parse(const char *path, metadata_list *out);

#endif /* PARSERS_ZIP_H */
