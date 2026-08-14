#include "metadata.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void metadata_init(MetadataList *list) {
    list->entries  = NULL;
    list->count    = 0;
    list->capacity = 0;
}

static int metadata_grow(MetadataList *list) {
    size_t new_cap = list->capacity == 0 ? 8 : list->capacity * 2;
    MetadataEntry *p = realloc(list->entries, new_cap * sizeof(*p));
    if (!p) return -1;
    list->entries  = p;
    list->capacity = new_cap;
    return 0;
}

int metadata_add(MetadataList *list, const char *key, const char *value) {
    if (list->count == list->capacity && metadata_grow(list) != 0) return -1;

    char *k = strdup(key   ? key   : "");
    char *v = strdup(value ? value : "");
    if (!k || !v) {
        free(k);
        free(v);
        return -1;
    }
    list->entries[list->count].key   = k;
    list->entries[list->count].value = v;
    list->count++;
    return 0;
}

bool metadata_has(const MetadataList *list, const char *key, const char *value) {
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->entries[i].key, key) == 0 &&
            strcmp(list->entries[i].value, value) == 0) {
            return true;
        }
    }
    return false;
}

int metadata_merge_unique(MetadataList *dst, const MetadataList *src) {
    for (size_t i = 0; i < src->count; i++) {
        const char *k = src->entries[i].key;
        const char *v = src->entries[i].value;
        if (metadata_has(dst, k, v)) continue;
        if (metadata_add(dst, k, v) != 0) return -1;
    }
    return 0;
}

int metadata_addf(MetadataList *list, const char *key, const char *fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);

    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_end(ap2);
        return -1;
    }

    char *buf = malloc((size_t)n + 1);
    if (!buf) {
        va_end(ap2);
        return -1;
    }
    vsnprintf(buf, (size_t)n + 1, fmt, ap2);
    va_end(ap2);

    int rc = metadata_add(list, key, buf);
    free(buf);
    return rc;
}

void metadata_print(const MetadataList *list) {
    for (size_t i = 0; i < list->count; i++) {
        printf("  %-24s : %s\n",
               list->entries[i].key,
               list->entries[i].value);
    }
}

void metadata_free(MetadataList *list) {
    if (!list) return;
    for (size_t i = 0; i < list->count; i++) {
        free(list->entries[i].key);
        free(list->entries[i].value);
    }
    free(list->entries);
    list->entries  = NULL;
    list->count    = 0;
    list->capacity = 0;
}
