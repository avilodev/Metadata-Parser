#ifndef METADATA_H
#define METADATA_H

#include <stdbool.h>
#include <stddef.h>

typedef struct MetadataEntry {
    char *key;
    char *value;
} MetadataEntry;

typedef struct MetadataList {
    MetadataEntry *entries;
    size_t         count;
    size_t         capacity;
} MetadataList;

void metadata_init(MetadataList *list);
int  metadata_add(MetadataList *list, const char *key, const char *value);
bool metadata_has(const MetadataList *list, const char *key, const char *value);
int  metadata_merge_unique(MetadataList *dst, const MetadataList *src);
int  metadata_addf(MetadataList *list, const char *key, const char *fmt, ...)
     __attribute__((format(printf, 3, 4)));
void metadata_print(const MetadataList *list);
void metadata_free(MetadataList *list);

#endif
