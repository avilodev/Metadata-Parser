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

#include "parsers/archives.h"
#include "parsers/bytecode.h"
#include "parsers/diskimg.h"
#include "parsers/fsimg.h"
#include "parsers/iso.h"
#include "parsers/misc.h"
#include "parsers/netcap.h"
#include "parsers/rawimg.h"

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

    { .name = "gzip",       .matches = gzip_matches,      .parse = gzip_parse      },
    { .name = "bzip2",      .matches = bzip2_matches,     .parse = bzip2_parse     },
    { .name = "xz",         .matches = xz_matches,        .parse = xz_parse        },
    { .name = "Zstandard",  .matches = zstd_matches,      .parse = zstd_parse      },
    { .name = "LZ4",        .matches = lz4_matches,       .parse = lz4_parse       },
    { .name = "7-Zip",      .matches = sevenzip_matches,  .parse = sevenzip_parse  },
    { .name = "RAR",        .matches = rar_matches,       .parse = rar_parse       },
    { .name = "cpio",       .matches = cpio_matches,      .parse = cpio_parse      },
    { .name = "CAB",        .matches = cab_matches,       .parse = cab_parse       },
    { .name = "ar",         .matches = ar_matches,        .parse = ar_parse        },
    { .name = "tar",        .matches = tar_matches,       .parse = tar_parse       },

    { .name = "QOI",        .matches = qoi_matches,       .parse = qoi_parse       },
    { .name = "DDS",        .matches = dds_matches,       .parse = dds_parse       },
    { .name = "Radiance",   .matches = hdr_matches,       .parse = hdr_parse       },

    { .name = "WebAssembly", .matches = wasm_matches,     .parse = wasm_parse      },
    { .name = "DEX",        .matches = dex_matches,       .parse = dex_parse       },
    { .name = "LLVM BC",    .matches = llvmbc_matches,    .parse = llvmbc_parse    },

    { .name = "pcapng",     .matches = pcapng_matches,    .parse = pcapng_parse    },
    { .name = "pcap",       .matches = pcap_matches,      .parse = pcap_parse      },

    { .name = "bplist",     .matches = bplist_matches,    .parse = bplist_parse    },
    { .name = "MIDI",       .matches = midi_matches,      .parse = midi_parse      },
    { .name = "AU Audio",   .matches = au_matches,        .parse = au_parse        },
    { .name = "Redis RDB",  .matches = rdb_matches,       .parse = rdb_parse       },
    { .name = "KeyStore",   .matches = jks_matches,       .parse = jks_parse       },
    { .name = "Git Pack",   .matches = gitpack_matches,   .parse = gitpack_parse   },
    { .name = "LNK",        .matches = lnk_matches,       .parse = lnk_parse       },
    { .name = "Torrent",    .matches = torrent_matches,   .parse = torrent_parse   },

    { .name = "QCOW2",      .matches = qcow2_matches,     .parse = qcow2_parse     },
    { .name = "VMDK",       .matches = vmdk_matches,      .parse = vmdk_parse      },
    { .name = "VHD",        .matches = vhd_matches,       .parse = vhd_parse       },
    { .name = "VHDX",       .matches = vhdx_matches,      .parse = vhdx_parse      },
    { .name = "VDI",        .matches = vdi_matches,       .parse = vdi_parse       },
    { .name = "GPT",        .matches = gpt_matches,       .parse = gpt_parse       },
    { .name = "ext2/3/4",   .matches = extfs_matches,     .parse = extfs_parse     },
    { .name = "ISO 9660",   .matches = iso9660_matches,   .parse = iso9660_parse   },
    { .name = "FAT",        .matches = fat_matches,       .parse = fat_parse       },
    { .name = "Sparse IMG", .matches = sparse_matches,    .parse = sparse_parse    },

    { .name = "ICO/CUR",    .matches = ico_matches,       .parse = ico_parse       },
    { .name = "Python PYC", .matches = pyc_matches,       .parse = pyc_parse       },
    { .name = "PEM",        .matches = pem_matches,       .parse = pem_parse       },
    { .name = "Netpbm",     .matches = pnm_matches,       .parse = pnm_parse       },
    { .name = "PCX",        .matches = pcx_matches,       .parse = pcx_parse       },
    { .name = "Script",     .matches = shebang_matches,   .parse = shebang_parse   },
    { .name = "MBR Disk",   .matches = mbr_matches,       .parse = mbr_parse       },
};

const FileParser *registry_get(size_t index) {
    if (index >= sizeof(k_registry) / sizeof(k_registry[0])) return NULL;
    return &k_registry[index];
}

size_t registry_count(void) {
    return sizeof(k_registry) / sizeof(k_registry[0]);
}
