#ifndef REGISTRY_H
#define REGISTRY_H

#include <stddef.h>
#include "parser.h"

const FileParser *registry_get(size_t index);
size_t            registry_count(void);

#endif
