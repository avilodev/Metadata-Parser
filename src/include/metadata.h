#ifndef METADATA_H
#define METADATA_H

#include <stdbool.h>
#include <stddef.h>

typedef struct metadata_entry {
	char *key;
	char *value;
} metadata_entry;

typedef struct metadata_list {
	metadata_entry *entries;
	size_t         count;
	size_t         capacity;
} metadata_list;

void metadata_init(metadata_list *list);
int  metadata_add(metadata_list *list, const char *key, const char *value);
bool metadata_has(const metadata_list *list, const char *key, const char *value);
int  metadata_merge_unique(metadata_list *dst, const metadata_list *src);
int  metadata_addf(metadata_list *list, const char *key, const char *fmt, ...)
	 __attribute__((format(printf, 3, 4)));
void metadata_print(const metadata_list *list);
void metadata_free(metadata_list *list);

#endif /* METADATA_H */
