#ifndef PARSERS_RAWIMG_H
#define PARSERS_RAWIMG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool qoi_matches(const uint8_t *buf, size_t len);
int  qoi_parse(const char *path, metadata_list *out);

bool dds_matches(const uint8_t *buf, size_t len);
int  dds_parse(const char *path, metadata_list *out);

bool ico_matches(const uint8_t *buf, size_t len);
int  ico_parse(const char *path, metadata_list *out);

bool pcx_matches(const uint8_t *buf, size_t len);
int  pcx_parse(const char *path, metadata_list *out);

bool hdr_matches(const uint8_t *buf, size_t len);
int  hdr_parse(const char *path, metadata_list *out);

bool pnm_matches(const uint8_t *buf, size_t len);
int  pnm_parse(const char *path, metadata_list *out);

#endif /* PARSERS_RAWIMG_H */
