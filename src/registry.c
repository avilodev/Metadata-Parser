#include "registry.h"

#include "parsers/png.h"
#include "parsers/jpeg.h"
#include "parsers/tiff.h"
#include "parsers/elf.h"
#include "parsers/pdf.h"
#include "parsers/zip.h"
#include "parsers/pe.h"
#include "parsers/mp4.h"
#include "parsers/mp3.h"
#include "parsers/flac.h"
#include "parsers/sqlite_db.h"
#include "parsers/gif.h"
#include "parsers/bmp.h"
#include "parsers/webp.h"
#include "parsers/macho.h"
#include "parsers/jclass.h"

static const FileParser k_registry[] = {
    { .name = "PNG",        .matches = png_matches,       .parse = png_parse       },
    { .name = "JPEG",       .matches = jpeg_matches,      .parse = jpeg_parse      },
    { .name = "WebP",       .matches = webp_matches,      .parse = webp_parse      },
    { .name = "GIF",        .matches = gif_matches,       .parse = gif_parse       },
    { .name = "BMP",        .matches = bmp_matches,       .parse = bmp_parse       },
    { .name = "TIFF",       .matches = tiff_matches,      .parse = tiff_parse      },
    { .name = "FLAC",       .matches = flac_matches,      .parse = flac_parse      },
    { .name = "MP3",        .matches = mp3_matches,       .parse = mp3_parse       },
    { .name = "MP4/MOV",    .matches = mp4_matches,       .parse = mp4_parse       },
    { .name = "ELF",        .matches = elf_matches,       .parse = elf_parse       },
    { .name = "Mach-O",     .matches = macho_matches,     .parse = macho_parse     },
    { .name = "PE/EXE",     .matches = pe_matches,        .parse = pe_parse        },
    { .name = "PDF",        .matches = pdf_matches,       .parse = pdf_parse       },
    { .name = "ZIP",        .matches = zip_matches,       .parse = zip_parse       },
    { .name = "SQLite",     .matches = sqlite_db_matches, .parse = sqlite_db_parse },
    { .name = "Java Class", .matches = jclass_matches,    .parse = jclass_parse    },
};

const FileParser *registry_get(size_t index) {
    if (index >= sizeof(k_registry) / sizeof(k_registry[0])) return NULL;
    return &k_registry[index];
}

size_t registry_count(void) {
    return sizeof(k_registry) / sizeof(k_registry[0]);
}
