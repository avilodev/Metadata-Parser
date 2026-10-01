#ifndef PARSERS_ELF_H
#define PARSERS_ELF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool elf_matches(const uint8_t *buf, size_t len);
int  elf_parse(const char *path, metadata_list *out);

#endif /* PARSERS_ELF_H */
