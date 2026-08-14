#ifndef PARSERS_NETCAP_H
#define PARSERS_NETCAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool pcap_matches(const uint8_t *buf, size_t len);
int  pcap_parse(const char *path, MetadataList *out);

bool pcapng_matches(const uint8_t *buf, size_t len);
int  pcapng_parse(const char *path, MetadataList *out);

#endif
