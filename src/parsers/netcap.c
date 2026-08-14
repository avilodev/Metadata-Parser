#include "parsers/netcap.h"

#include <stdio.h>
#include <string.h>

#include "byteorder.h"
#include "file_io.h"

#define MAP_OR_FAIL(path, buf, size) \
    size_t size = 0; \
    uint8_t *buf = file_io_mmap(path, &size); \
    if (!buf) return -1

static const char *link_type(uint32_t t) {
    switch (t) {
        case 0:   return "BSD loopback";
        case 1:   return "Ethernet";
        case 6:   return "IEEE 802.5 Token Ring";
        case 8:   return "SLIP";
        case 9:   return "PPP";
        case 101: return "raw IP";
        case 105: return "IEEE 802.11 wireless";
        case 113: return "Linux cooked capture";
        case 127: return "802.11 with radiotap";
        case 228: return "IPv4";
        case 229: return "IPv6";
        case 276: return "Linux cooked capture v2";
    }
    return NULL;
}

bool pcap_matches(const uint8_t *buf, size_t len) {
    if (len < 4) return false;
    uint32_t m = le32(buf);
    return m == 0xA1B2C3D4u || m == 0xD4C3B2A1u
        || m == 0xA1B23C4Du || m == 0x4D3CB2A1u;
}

int pcap_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    uint32_t m  = le32(buf);
    bool little = (m == 0xA1B2C3D4u || m == 0xA1B23C4Du);
    bool nanos  = (m == 0xA1B23C4Du || m == 0x4D3CB2A1u);

    metadata_add(out, "Format",     "pcap capture");
    metadata_add(out, "Byte Order", little ? "little-endian" : "big-endian");
    metadata_add(out, "Timestamps", nanos ? "nanosecond" : "microsecond");

    if (size >= 24) {
        uint16_t major = little ? le16(buf + 4) : be16(buf + 4);
        uint16_t minor = little ? le16(buf + 6) : be16(buf + 6);
        uint32_t snap  = little ? le32(buf + 16) : be32(buf + 16);
        uint32_t link  = little ? le32(buf + 20) : be32(buf + 20);

        metadata_addf(out, "Version",     "%u.%u", major, minor);
        metadata_addf(out, "Snapshot Length", "%u bytes", snap);

        const char *ln = link_type(link);
        if (ln) metadata_addf(out, "Link Type", "%s (%u)", ln, link);
        else    metadata_addf(out, "Link Type", "%u", link);

        size_t off = 24;
        size_t packets = 0;
        uint64_t bytes = 0;
        while (off + 16 <= size && packets < 5000000) {
            uint32_t caplen = little ? le32(buf + off + 8) : be32(buf + off + 8);
            if (caplen > size - off - 16) break;
            bytes += caplen;
            packets++;
            off += 16 + caplen;
        }
        metadata_addf(out, "Packet Count", "%zu", packets);
        metadata_addf(out, "Captured Bytes", "%llu", (unsigned long long)bytes);
    }

    file_io_munmap(buf, size);
    return 0;
}

bool pcapng_matches(const uint8_t *buf, size_t len) {
    if (len < 12) return false;
    if (le32(buf) != 0x0A0D0D0Au) return false;
    uint32_t bom = le32(buf + 8);
    return bom == 0x1A2B3C4Du || bom == 0x4D3C2B1Au;
}

int pcapng_parse(const char *path, MetadataList *out) {
    MAP_OR_FAIL(path, buf, size);

    bool little = le32(buf + 8) == 0x1A2B3C4Du;

    metadata_add (out, "Format",     "pcapng capture");
    metadata_add (out, "Byte Order", little ? "little-endian" : "big-endian");
    metadata_addf(out, "Version",    "%u.%u",
                  little ? le16(buf + 12) : be16(buf + 12),
                  little ? le16(buf + 14) : be16(buf + 14));

    uint32_t block_len = little ? le32(buf + 4) : be32(buf + 4);
    if (block_len > 28 && block_len <= size) {
        size_t off = 24;
        int guard = 0;
        while (off + 4 <= block_len && guard++ < 64) {
            uint16_t code = little ? le16(buf + off)     : be16(buf + off);
            uint16_t olen = little ? le16(buf + off + 2) : be16(buf + off + 2);
            if (code == 0) break;
            if (off + 4 + olen > block_len) break;

            const char *key = code == 2 ? "Capture Hardware"
                            : code == 3 ? "Capture OS"
                            : code == 4 ? "Capture Application"
                            : code == 1 ? "Comment" : NULL;
            if (key && olen > 0) {
                char val[256];
                size_t n = olen < sizeof(val) - 1 ? olen : sizeof(val) - 1;
                memcpy(val, buf + off + 4, n);
                val[n] = 0;
                metadata_add(out, key, val);
            }
            off += 4 + olen + ((4 - (olen & 3)) & 3);
        }
    }

    size_t off = 0;
    size_t blocks = 0;
    size_t packets = 0;
    while (off + 12 <= size && blocks < 5000000) {
        uint32_t type = little ? le32(buf + off)     : be32(buf + off);
        uint32_t blen = little ? le32(buf + off + 4) : be32(buf + off + 4);
        if (blen < 12 || blen > size - off) break;
        if (type == 0x00000006u || type == 0x00000003u) packets++;
        if (type == 0x00000001u) {
            uint32_t lt = little ? le16(buf + off + 8) : be16(buf + off + 8);
            const char *ln = link_type(lt);
            if (ln) metadata_add(out, "Link Type", ln);
        }
        blocks++;
        off += blen;
    }
    metadata_addf(out, "Block Count",  "%zu", blocks);
    metadata_addf(out, "Packet Count", "%zu", packets);

    file_io_munmap(buf, size);
    return 0;
}
