#ifndef PARSERS_MISC_H
#define PARSERS_MISC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool bplist_matches(const uint8_t *buf, size_t len);
int  bplist_parse(const char *path, MetadataList *out);

bool midi_matches(const uint8_t *buf, size_t len);
int  midi_parse(const char *path, MetadataList *out);

bool au_matches(const uint8_t *buf, size_t len);
int  au_parse(const char *path, MetadataList *out);

bool rdb_matches(const uint8_t *buf, size_t len);
int  rdb_parse(const char *path, MetadataList *out);

bool jks_matches(const uint8_t *buf, size_t len);
int  jks_parse(const char *path, MetadataList *out);

bool torrent_matches(const uint8_t *buf, size_t len);
int  torrent_parse(const char *path, MetadataList *out);

bool shebang_matches(const uint8_t *buf, size_t len);
int  shebang_parse(const char *path, MetadataList *out);

bool lnk_matches(const uint8_t *buf, size_t len);
int  lnk_parse(const char *path, MetadataList *out);

bool pem_matches(const uint8_t *buf, size_t len);
int  pem_parse(const char *path, MetadataList *out);

bool gitpack_matches(const uint8_t *buf, size_t len);
int  gitpack_parse(const char *path, MetadataList *out);

#endif
