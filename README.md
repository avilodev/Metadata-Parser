# metadata_parser

A fast, modular file metadata extractor written in C. Detects file types via magic bytes and extracts all available metadata using one thread per file.

## Build

```sh
make
```

Binary is placed at `bin/metadata_parser`.

## Usage

```sh
./bin/metadata_parser file1 file2 ...
```

## Supported Formats

| Format | Metadata Extracted |
|--------|--------------------|
| PNG | Dimensions, bit depth, color type, DPI, timestamps, text chunks |
| JPEG | Dimensions, JFIF version, EXIF (full), GPS coordinates, camera settings |
| TIFF | Full EXIF/IFD walking, GPS, all standard tags |
| WebP | Dimensions, VP8 variant, ICC, EXIF, XMP |
| GIF | Dimensions, version, frame count, color table |
| BMP | Dimensions, bit depth, compression, DPI |
| MP4/MOV | Duration, codec, resolution, sample rate, creation time, iTunes tags |
| MP3 | ID3v2 tags (all frames), ID3v1, MPEG bitrate/sample rate/channels |
| FLAC | Sample rate, channels, bit depth, total samples, MD5, Vorbis comments |
| PDF | Version, page count, title/author/subject/keywords, encryption, xref type |
| ZIP | Entry count, compression methods, ratio, encrypted entries, container type (JAR/APK) |
| ELF | Class, architecture, entry point, section/program header counts |
| PE/EXE | Machine, sections, timestamp, imports, security features, subsystem |
| Mach-O | Architecture (fat/single), UUID, load commands, dylibs, min OS version |
| SQLite | Page size, encoding, schema version, SQLite version |
| Java .class | Class name, major version (Java version), access flags |

## Architecture

- **`src/main.c`** — argument parsing, one `pthread_t` per file
- **`src/registry.c`** — static table of `FileParser` vtables, dispatched by magic bytes
- **`src/parsers/`** — one `.c`/`.h` pair per format
- **`src/include/metadata.h`** — `MetadataList` key/value store
- **`src/file_io.c`** — `mmap`/`munmap` wrappers
