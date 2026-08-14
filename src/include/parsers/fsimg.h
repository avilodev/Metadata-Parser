#ifndef PARSERS_FSIMG_H
#define PARSERS_FSIMG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool fat_matches(const uint8_t *buf, size_t len);
int  fat_parse(const char *path, MetadataList *out);

bool mbr_matches(const uint8_t *buf, size_t len);
int  mbr_parse(const char *path, MetadataList *out);

bool sparse_matches(const uint8_t *buf, size_t len);
int  sparse_parse(const char *path, MetadataList *out);

#endif
