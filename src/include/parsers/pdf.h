#ifndef PARSERS_PDF_H
#define PARSERS_PDF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool pdf_matches(const uint8_t *buf, size_t len);
int  pdf_parse(const char *path, metadata_list *out);

#endif /* PARSERS_PDF_H */
