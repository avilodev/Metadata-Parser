#ifndef PARSERS_FSIMG_H
#define PARSERS_FSIMG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool fat_matches(const uint8_t *buf, size_t len);
int  fat_parse(const char *path, metadata_list *out);

bool mbr_matches(const uint8_t *buf, size_t len);
int  mbr_parse(const char *path, metadata_list *out);

bool sparse_matches(const uint8_t *buf, size_t len);
int  sparse_parse(const char *path, metadata_list *out);

#endif /* PARSERS_FSIMG_H */
