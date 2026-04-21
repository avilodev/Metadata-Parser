#include "parsers/tiff.h"

#include "file_io.h"
#include "parsers/exif.h"

bool tiff_matches(const uint8_t *buf, size_t len) {
    if (len < 4) return false;
    if (buf[0] == 'I' && buf[1] == 'I' && buf[2] == 0x2A && buf[3] == 0x00) return true;
    if (buf[0] == 'M' && buf[1] == 'M' && buf[2] == 0x00 && buf[3] == 0x2A) return true;
    /* TODO: BigTIFF magic 0x002B (II+\0 or MM\0+) and camera raw variants
     *       (CR2 "CR" marker at offset 8, NEF/DNG just have TIFF magic). */
    return false;
}

int tiff_parse(const char *path, MetadataList *out) {
    size_t   size = 0;
    uint8_t *buf  = file_io_mmap(path, &size);
    if (!buf) return -1;

    if (!tiff_matches(buf, size)) {
        file_io_munmap(buf, size);
        return -1;
    }

    metadata_add (out, "Format",    "TIFF");
    metadata_addf(out, "File Size", "%zu bytes", size);

    int rc = exif_parse_tiff(buf, size, out);
    file_io_munmap(buf, size);
    return rc;
}
