# metadata_parser

A fast, modular file metadata extractor written in C. Detects file types via magic bytes and extracts all available metadata using one thread per file. 60 formats, no external dependencies.

Every file also goes through two format-independent passes, so metadata comes back even for formats with no dedicated parser.

## Build

```sh
make
```

Binary is placed at `bin/metadata_parser`.

## Usage

```sh
./bin/metadata_parser file1 file2 ...
```

Other targets:

```sh
make test       # build, generate fixtures in tests/, parse them
make fixtures   # regenerate tests/ fixtures (python3 + Pillow required; ffmpeg,
                #   qemu-img, mke2fs, xorriso, clang, openssl used when present)
make asan       # rebuild with AddressSanitizer + UBSan
make help       # list all targets
```

Exit status: `0` when every file yielded metadata, `1` on a usage error, `2` on
allocation failure, `3` when a file yielded nothing. Since the filesystem pass
succeeds on anything readable, `3` now means the file could not be opened at
all — an unrecognised format exits `0`.

## Universal Passes

These run on every file, in addition to any format parser that matched.

| Pass | Trigger | Metadata Extracted |
|------|---------|--------------------|
| EXIF | `Exif\0\0` followed by a TIFF header | Full IFD walk, GPS, camera settings (shared with the TIFF/JPEG parsers) |
| XMP | `<x:xmpmeta` … `</x:xmpmeta>` | ~70 properties across dc, xmp, photoshop, tiff, exif, aux, pdf, xmpMM, xmpRights, Iptc4xmpCore, xmpDM, crs |
| ICC | `acsp` at profile offset 36 | Version, device class, color space, PCS, platform, CMM, rendering intent, creation date, description, copyright |
| IPTC | Photoshop `8BIM` image resource blocks | 30 IPTC-NAA datasets (caption, keywords, by-line, location, copyright), plus resolution info |
| ID3 | ID3v2 tag with a valid first frame, or trailing `TAG` | Full ID3v2 frame set and ID3v1 fields (shared with the MP3 parser) |
| Filesystem | always | Name, type, size, permissions, owner, group, hard links, mtime/atime/ctime, symlink target |

This is where formats without a parser still produce results — an EPS, an `.ai`
file, or a raw camera file carries XMP that the scanner reads directly. Each
signature is structurally validated before it is trusted, so random byte
sequences in binaries do not produce phantom tags.

Blocks found by both a format parser and the scanner are merged and deduplicated,
so nothing is reported twice.

## Supported Formats

60 formats are dispatched by magic bytes.

### Images, audio, video

| Format | Metadata Extracted |
|--------|--------------------|
| PNG | Dimensions, bit depth, color type, DPI, timestamps, text chunks |
| JPEG | Dimensions, JFIF version, EXIF (full), GPS coordinates, camera settings, XMP, ICC, IPTC |
| TIFF | Full EXIF/IFD walking, GPS, all standard tags |
| WebP | Dimensions, VP8 variant, ICC, EXIF, XMP |
| GIF | Dimensions, version, frame count, color table |
| BMP | Dimensions, bit depth, compression, DPI |
| MP4/MOV | Duration, codec, resolution, sample rate, creation time, iTunes tags |
| MP3 | ID3v2 tags (all frames), ID3v1, MPEG bitrate/sample rate/channels |
| FLAC | Sample rate, channels, bit depth, total samples, MD5, Vorbis comments |
| QOI | Dimensions, channels, colour space |
| DDS | Dimensions, mipmaps, pixel format, cubemap flag |
| ICO/CUR | Image count, per-image dimensions and bit depth |
| PCX | Dimensions, version, bit depth, planes, DPI |
| Radiance HDR | Dimensions, pixel format, exposure, gamma, software |
| Netpbm | Subtype (PBM/PGM/PPM), dimensions, max value, bit depth |
| MIDI | Type, track count, timing division, track name, copyright |
| AU | Encoding, sample rate, channels, duration |

### Archives and compression

| Format | Metadata Extracted |
|--------|--------------------|
| gzip | Original filename, timestamp, source OS, CRC32, uncompressed size, ratio |
| bzip2 | Block size, stream state |
| xz | Integrity check type, footer validity |
| Zstandard | Uncompressed size, single-segment and checksum flags |
| LZ4 | Frame version, block independence and checksums, max block size |
| 7-Zip | Version, next-header offset, size, CRC |
| RAR | Version family (1.5-4.x or 5.0+) |
| tar | Variant, first entry name/size/mode/mtime, owner, group, entry count |
| cpio | Variant (newc/CRC/odc), first entry name, size, mode, mtime |
| CAB | Cabinet size, version, folder and file counts, set ID |
| ar | Archive kind (Debian package / static library), first member, member count |

### Executables and bytecode

| Format | Metadata Extracted |
|--------|--------------------|
| ELF | Class, architecture, entry point, section/program header counts |
| PE/EXE | Machine, sections, timestamp, imports, security features, subsystem |
| Mach-O | Architecture (fat/single), UUID, load commands, dylibs, min OS version |
| Java .class | Class name, major version (Java version), access flags |
| WebAssembly | Version, section list, custom sections, import/function/export counts |
| Android DEX | Version, SHA-1, checksum, string/type/field/method/class counts |
| Python .pyc | Magic number, Python version, invalidation mode, source mtime and size |
| LLVM bitcode | Container kind, wrapper offsets, CPU type |

### Filesystems, disk images, data

| Format | Metadata Extracted |
|--------|--------------------|
| SQLite | Page size, encoding, schema version, SQLite version |
| QCOW2 | Version, virtual size, cluster bits, encryption, backing file, snapshots |
| VMDK | Variant, version, capacity, grain size |
| VHD | Format version, creator app/version/host, sizes, disk type, created |
| VHDX | Creator string |
| VDI | Description, version, image type, disk size, block size and count |
| GPT | Revision, header size, usable LBA range, disk GUID, entry count |
| ext2/3/4 | Variant, block/inode counts, free space, label, UUID, mount count |
| pcap | Byte order, timestamp precision, version, snaplen, link type, packet count |
| pcapng | Byte order, version, capture hardware/OS/application, block and packet counts |
| Redis RDB | RDB version |
| Git packfile | Pack version, object count, checksum |
| ISO 9660 | Volume name, publisher, data preparer, application, volume size, timestamps, Joliet level, Rock Ridge, El Torito boot, UDF bridge |
| FAT12/16/32 | FAT type, OEM name, label, serial, cluster geometry, volume size, root cluster, FSInfo |
| MBR disk image | Disk signature, per-partition type/LBA/size/bootable flag, partition count |
| Android sparse | Version, block size, block and chunk counts, expanded size, chunk type breakdown |

### Documents and misc

| Format | Metadata Extracted |
|--------|--------------------|
| PDF | Version, page count, title/author/subject/keywords, encryption, xref type |
| ZIP | Entry count, compression methods, ratio, encrypted entries, container type (JAR/APK) |
| bplist | Version, offset/reference sizes, object count, root object |
| Java KeyStore | Store type (JKS/JCEKS), version, entry count |
| BitTorrent | Tracker, name, comment, created by/date, piece length, content length, private |
| Windows LNK | Target timestamps, size, attributes, present structures, window state |
| PEM | Block type, additional block types, block count |
| Script | Interpreter, arguments, full shebang line, line count |

## Architecture

- **`src/main.c`** — argument parsing, one `pthread_t` per file
- **`src/parser.c`** — runs the matching format parser, then the universal passes
- **`src/registry.c`** — static table of `FileParser` vtables, dispatched by magic bytes
- **`src/scan.c`** — signature scan for embedded blocks, plus the filesystem pass
- **`src/parsers/`** — one `.c`/`.h` pair per major format; small header-only
  formats are grouped by family (`archives.c`, `rawimg.c`, `bytecode.c`,
  `diskimg.c`, `fsimg.c`, `netcap.c`, `misc.c`)
- **`src/parsers/exif.c`**, **`xmp.c`**, **`icc.c`**, **`iptc.c`**, **`id3.c`** — shared block parsers, not in the registry; called by both format parsers and the scanner
- **`src/include/metadata.h`** — `MetadataList` key/value store with unique-merge
- **`src/include/byteorder.h`** — shared fixed-endian readers (`le16`…`be64`)
- **`src/file_io.c`** — `mmap`/`munmap` wrappers

## Adding a Format

1. Write `src/parsers/<fmt>.c` and `src/include/parsers/<fmt>.h` exposing
   `<fmt>_matches` and `<fmt>_parse` (see `src/include/parser.h`).
2. Add one row to the table in `src/registry.c`.

Dispatch is first-match-wins over that ordered table, so container-derived
formats must be listed above the container they share magic bytes with — an
OOXML or EPUB entry belongs above `ZIP`, and HEIC/AVIF above `MP4/MOV`.
Conversely, weak magics (a single byte, or a short ASCII prefix) belong at the
bottom so they cannot shadow a stronger match.

`matches()` receives the whole file as an `mmap`, so a magic at any offset is
reachable — tar at 257, GPT at 512, ext at 1080, ISO 9660 at 32769. Mapping is
lazy, so a prefix check still only faults in the first page. When a file cannot
be mapped (empty, or not a regular file) the dispatcher falls back to reading
`PARSER_MAGIC_PEEK_BYTES` (2048) bytes instead, so `matches()` must always
respect the `len` it is given.
