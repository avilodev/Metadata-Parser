#ifndef PARSERS_GIF_H
#define PARSERS_GIF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool gif_matches(const uint8_t *buf, size_t len);
int  gif_parse(const char *path, metadata_list *out);

#endif /* PARSERS_GIF_H */
