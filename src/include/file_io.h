#ifndef FILE_IO_H
#define FILE_IO_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

ssize_t file_io_peek(const char *path, void *buf, size_t n);
void   *file_io_mmap(const char *path, size_t *out_size);
void    file_io_munmap(void *addr, size_t size);

#endif /* FILE_IO_H */
