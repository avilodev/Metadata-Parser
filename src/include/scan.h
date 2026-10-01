#ifndef SCAN_H
#define SCAN_H

#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

void scan_embedded(const uint8_t *buf, size_t size, metadata_list *out);

void scan_fileinfo(const char *path, metadata_list *out);

#endif /* SCAN_H */
