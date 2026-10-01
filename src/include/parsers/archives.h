#ifndef PARSERS_ARCHIVES_H
#define PARSERS_ARCHIVES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool gzip_matches(const uint8_t *buf, size_t len);
int  gzip_parse(const char *path, metadata_list *out);

bool bzip2_matches(const uint8_t *buf, size_t len);
int  bzip2_parse(const char *path, metadata_list *out);

bool xz_matches(const uint8_t *buf, size_t len);
int  xz_parse(const char *path, metadata_list *out);

bool zstd_matches(const uint8_t *buf, size_t len);
int  zstd_parse(const char *path, metadata_list *out);

bool lz4_matches(const uint8_t *buf, size_t len);
int  lz4_parse(const char *path, metadata_list *out);

bool sevenzip_matches(const uint8_t *buf, size_t len);
int  sevenzip_parse(const char *path, metadata_list *out);

bool rar_matches(const uint8_t *buf, size_t len);
int  rar_parse(const char *path, metadata_list *out);

bool tar_matches(const uint8_t *buf, size_t len);
int  tar_parse(const char *path, metadata_list *out);

bool cab_matches(const uint8_t *buf, size_t len);
int  cab_parse(const char *path, metadata_list *out);

bool cpio_matches(const uint8_t *buf, size_t len);
int  cpio_parse(const char *path, metadata_list *out);

bool ar_matches(const uint8_t *buf, size_t len);
int  ar_parse(const char *path, metadata_list *out);

#endif /* PARSERS_ARCHIVES_H */
