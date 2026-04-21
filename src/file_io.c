#include "file_io.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

ssize_t file_io_peek(const char *path, void *buf, size_t n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;

    uint8_t *dst   = (uint8_t *)buf;
    size_t   total = 0;
    while (total < n) {
        ssize_t r = read(fd, dst + total, n - total);
        if (r == 0) break;
        if (r < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return -1;
        }
        total += (size_t)r;
    }
    close(fd);
    return (ssize_t)total;
}

void *file_io_mmap(const char *path, size_t *out_size) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return NULL;

    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) {
        close(fd);
        return NULL;
    }

    size_t size = (size_t)st.st_size;
    void  *addr = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);

    if (addr == MAP_FAILED) return NULL;
    if (out_size) *out_size = size;
    return addr;
}

void file_io_munmap(void *addr, size_t size) {
    if (addr && addr != MAP_FAILED && size > 0) {
        munmap(addr, size);
    }
}
