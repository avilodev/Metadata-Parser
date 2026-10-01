#ifndef PARSERS_PE_H
#define PARSERS_PE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool pe_matches(const uint8_t *buf, size_t len);
int  pe_parse(const char *path, metadata_list *out);

#endif /* PARSERS_PE_H */
