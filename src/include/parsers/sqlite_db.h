#ifndef PARSERS_SQLITE_DB_H
#define PARSERS_SQLITE_DB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "metadata.h"

bool sqlite_db_matches(const uint8_t *buf, size_t len);
int  sqlite_db_parse(const char *path, metadata_list *out);

#endif /* PARSERS_SQLITE_DB_H */
