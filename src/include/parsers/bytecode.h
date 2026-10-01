#ifndef PARSERS_BYTECODE_H
#define PARSERS_BYTECODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool wasm_matches(const uint8_t *buf, size_t len);
int  wasm_parse(const char *path, metadata_list *out);

bool dex_matches(const uint8_t *buf, size_t len);
int  dex_parse(const char *path, metadata_list *out);

bool pyc_matches(const uint8_t *buf, size_t len);
int  pyc_parse(const char *path, metadata_list *out);

bool llvmbc_matches(const uint8_t *buf, size_t len);
int  llvmbc_parse(const char *path, metadata_list *out);

#endif /* PARSERS_BYTECODE_H */
