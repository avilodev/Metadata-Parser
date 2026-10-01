#ifndef PARSERS_JCLASS_H
#define PARSERS_JCLASS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool jclass_matches(const uint8_t *buf, size_t len);
int  jclass_parse(const char *path, metadata_list *out);

#endif /* PARSERS_JCLASS_H */
