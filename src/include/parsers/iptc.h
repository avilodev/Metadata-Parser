#ifndef PARSERS_IPTC_H
#define PARSERS_IPTC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool iptc_irb_looks_valid(const uint8_t *p, size_t len);

size_t iptc_parse_irb(const uint8_t *p, size_t len, metadata_list *out);

#endif /* PARSERS_IPTC_H */
