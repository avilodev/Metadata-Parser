#ifndef PARSERS_DISKIMG_H
#define PARSERS_DISKIMG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool qcow2_matches(const uint8_t *buf, size_t len);
int  qcow2_parse(const char *path, MetadataList *out);

bool vmdk_matches(const uint8_t *buf, size_t len);
int  vmdk_parse(const char *path, MetadataList *out);

bool vhd_matches(const uint8_t *buf, size_t len);
int  vhd_parse(const char *path, MetadataList *out);

bool vhdx_matches(const uint8_t *buf, size_t len);
int  vhdx_parse(const char *path, MetadataList *out);

bool vdi_matches(const uint8_t *buf, size_t len);
int  vdi_parse(const char *path, MetadataList *out);

bool gpt_matches(const uint8_t *buf, size_t len);
int  gpt_parse(const char *path, MetadataList *out);

bool extfs_matches(const uint8_t *buf, size_t len);
int  extfs_parse(const char *path, MetadataList *out);

#endif
