#!/usr/bin/env python3
import os
import plistlib
import py_compile
import shutil
import struct
import subprocess
import sys

from PIL import Image

OUT = os.path.dirname(os.path.abspath(__file__))
EXT = os.path.join(OUT, "ext")
made = []


def p(name):
    return os.path.join(EXT, name)


def emit(path):
    made.append(path)
    return path


def run(cmd, **kw):
    return subprocess.run(cmd, check=True, capture_output=True, **kw)


def have(tool):
    return shutil.which(tool) is not None


def payload():
    src = p("payload.txt")
    with open(src, "w") as f:
        for i in range(200):
            f.write(f"line {i} of fixture payload data\n")
    return src


def compressors(src):
    if have("gzip"):
        tmp = p("sample.txt")
        shutil.copy(src, tmp)
        run(["gzip", "-9", "-f", tmp])
        emit(p("sample.txt.gz"))
    if have("bzip2"):
        tmp = p("sample2.txt")
        shutil.copy(src, tmp)
        run(["bzip2", "-9", "-f", tmp])
        emit(p("sample2.txt.bz2"))
    if have("xz"):
        tmp = p("sample3.txt")
        shutil.copy(src, tmp)
        run(["xz", "-9", "-f", tmp])
        emit(p("sample3.txt.xz"))


def archivers(src):
    if have("tar"):
        run(["tar", "-cf", p("bundle.tar"), "-C", EXT, os.path.basename(src)])
        emit(p("bundle.tar"))
    if have("cpio"):
        with open(p("bundle.cpio"), "wb") as f:
            proc = subprocess.run(
                ["cpio", "-o", "-H", "newc"],
                input=os.path.basename(src).encode() + b"\n",
                stdout=f, stderr=subprocess.DEVNULL, cwd=EXT)
            if proc.returncode == 0:
                emit(p("bundle.cpio"))
    if have("ar"):
        run(["ar", "rc", p("library.a"), src])
        emit(p("library.a"))


def disk_images():
    if not have("qemu-img"):
        return
    for fmt, name in (("qcow2", "disk.qcow2"), ("vmdk", "disk.vmdk"),
                      ("vpc", "disk.vhd"), ("vhdx", "disk.vhdx"),
                      ("vdi", "disk.vdi")):
        try:
            run(["qemu-img", "create", "-f", fmt, p(name), "8M"])
            emit(p(name))
        except subprocess.CalledProcessError:
            pass


def ext_filesystem():
    if not have("mke2fs"):
        return
    img = p("volume.ext4")
    with open(img, "wb") as f:
        f.truncate(4 * 1024 * 1024)
    try:
        run(["mke2fs", "-q", "-F", "-t", "ext4", "-L", "FIXTUREFS", img])
        emit(img)
    except subprocess.CalledProcessError:
        pass


def toolchain():
    csrc = p("unit.c")
    with open(csrc, "w") as f:
        f.write("int square(int x) { return x * x; }\n")
    if have("clang"):
        try:
            run(["clang", "-c", "-emit-llvm", "-o", p("unit.bc"), csrc])
            emit(p("unit.bc"))
        except subprocess.CalledProcessError:
            pass
        try:
            run(["clang", "--target=wasm32", "-nostdlib", "-Wl,--no-entry",
                 "-Wl,--export-all", "-o", p("unit.wasm"), csrc])
            emit(p("unit.wasm"))
        except subprocess.CalledProcessError:
            pass


def certificates():
    if not have("openssl"):
        return
    try:
        run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
             "-keyout", p("key.pem"), "-out", p("cert.pem"),
             "-days", "1", "-subj", "/CN=fixture.example"])
        emit(p("cert.pem"))
    except subprocess.CalledProcessError:
        pass


def python_artifacts():
    src = p("module.py")
    with open(src, "w") as f:
        f.write("VALUE = 42\n\n\ndef compute():\n    return VALUE * 2\n")
    pyc = p("module.pyc")
    py_compile.compile(src, cfile=pyc, doraise=True)
    emit(pyc)

    data = {"Name": "Fixture", "Count": 3, "Enabled": True,
            "Tags": ["alpha", "beta"]}
    with open(p("settings.plist"), "wb") as f:
        plistlib.dump(data, f, fmt=plistlib.FMT_BINARY)
    emit(p("settings.plist"))


def pillow_images():
    img = Image.new("RGB", (48, 32), (200, 60, 60))
    img.save(p("icon.ico"), sizes=[(16, 16), (32, 32)])
    emit(p("icon.ico"))
    img.save(p("paint.pcx"))
    emit(p("paint.pcx"))
    img.save(p("image.ppm"))
    emit(p("image.ppm"))


def write(name, data):
    with open(p(name), "wb") as f:
        f.write(data)
    return emit(p(name))


def handcrafted():
    write("frame.zst",
          struct.pack("<IB B", 0xFD2FB528, 0x20, 100)
          + struct.pack("<I", 0x000321)[:3] + b"x" * 100)

    write("frame.lz4",
          struct.pack("<IBB", 0x184D2204, 0x68, 0x70)
          + struct.pack("<Q", 4096) + b"\x00" + b"y" * 32)

    write("archive.7z",
          b"7z\xbc\xaf\x27\x1c" + bytes([0, 4])
          + struct.pack("<I", 0xDEADBEEF)
          + struct.pack("<Q", 512) + struct.pack("<Q", 96)
          + struct.pack("<I", 0xCAFEBABE) + b"\x00" * 64)

    write("archive.rar", b"Rar!\x1a\x07\x00" + b"\x00" * 64)

    write("setup.cab",
          b"MSCF" + b"\x00" * 4 + struct.pack("<I", 4096) + b"\x00" * 4
          + struct.pack("<I", 44) + b"\x00" * 4 + bytes([3, 1])
          + struct.pack("<HHHH", 2, 5, 0, 1234) + b"\x00" * 16)

    write("image.qoi",
          b"qoif" + struct.pack(">II", 320, 240) + bytes([4, 0])
          + b"\x00" * 64 + b"\x00" * 7 + b"\x01")

    dds = bytearray(128)
    dds[0:4] = b"DDS "
    struct.pack_into("<I", dds, 4, 124)
    struct.pack_into("<I", dds, 8, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x8)
    struct.pack_into("<I", dds, 12, 256)
    struct.pack_into("<I", dds, 16, 512)
    struct.pack_into("<I", dds, 20, 2048)
    struct.pack_into("<I", dds, 28, 9)
    struct.pack_into("<I", dds, 76, 32)
    struct.pack_into("<I", dds, 80, 0x4)
    dds[84:88] = b"DXT5"
    struct.pack_into("<I", dds, 112, 0x200)
    write("texture.dds", bytes(dds) + b"\x00" * 64)

    write("scene.hdr",
          b"#?RADIANCE\n"
          b"FORMAT=32-bit_rle_rgbe\n"
          b"EXPOSURE=1.250000\n"
          b"SOFTWARE=Fixture Renderer 2.0\n"
          b"\n"
          b"-Y 256 +X 512\n" + b"\x02\x02\x01\x00" * 32)

    dex = bytearray(112)
    dex[0:8] = b"dex\n035\x00"
    struct.pack_into("<I", dex, 8, 0x12345678)
    dex[12:32] = bytes(range(20))
    struct.pack_into("<I", dex, 32, 112)
    struct.pack_into("<I", dex, 36, 112)
    struct.pack_into("<I", dex, 40, 0x12345678)
    for off, val in ((56, 84), (64, 21), (72, 17), (80, 9), (88, 33), (96, 4)):
        struct.pack_into("<I", dex, off, val)
    write("classes.dex", bytes(dex))

    pkt = struct.pack("<IIII", 1700000000, 123456, 60, 60) + b"\x00" * 60
    write("capture.pcap",
          struct.pack("<IHHiIII", 0xA1B2C3D4, 2, 4, 0, 0, 65535, 1) + pkt * 3)

    opts = b""
    for code, text in ((3, b"Linux 6.6 fixture"), (4, b"Fixture Capture 1.2")):
        pad = (4 - (len(text) & 3)) & 3
        opts += struct.pack("<HH", code, len(text)) + text + b"\x00" * pad
    opts += struct.pack("<HH", 0, 0)
    shb_len = 28 + len(opts)
    shb = (struct.pack("<III", 0x0A0D0D0A, shb_len, 0x1A2B3C4D)
           + struct.pack("<HHq", 1, 0, -1) + opts
           + struct.pack("<I", shb_len))
    idb = struct.pack("<IIHHII", 0x00000001, 20, 1, 0, 65535, 20)
    write("capture.pcapng", shb + idb)

    track = (b"\x00\xff\x03\x0eFixture Melody"
             b"\x00\xff\x02\x11(c) 2026 Fixture"
             b"\x00\xff\x2f\x00")
    write("song.mid",
          b"MThd" + struct.pack(">IHHH", 6, 1, 2, 480)
          + b"MTrk" + struct.pack(">I", len(track)) + track)

    write("sound.au",
          b".snd" + struct.pack(">IIIII", 24, 176400, 3, 44100, 2)
          + b"\x00" * 256)

    write("dump.rdb", b"REDIS0011" + b"\xfe\x00\xfb\x02\x00" + b"\x00" * 32)

    write("store.jks",
          struct.pack(">III", 0xFEEDFEED, 2, 3) + b"\x00" * 32)

    def bstr(v):
        return str(len(v)).encode() + b":" + v

    name = b"fixture-payload.bin"
    torrent = (b"d" + bstr(b"announce") + bstr(b"http://tracker.fixture.example:6969/announce")
               + bstr(b"comment") + bstr(b"A fixture torrent file")
               + bstr(b"created by") + bstr(b"Fixture Maker 1.0")
               + bstr(b"creation date") + b"i1755000000e"
               + bstr(b"encoding") + bstr(b"UTF-8")
               + bstr(b"info") + b"d" + bstr(b"length") + b"i1048576e"
               + bstr(b"name") + bstr(name)
               + bstr(b"piece length") + b"i16384e"
               + bstr(b"private") + b"i1e" + b"ee")
    write("payload.torrent", torrent)

    write("deploy.sh",
          b"#!/usr/bin/env bash -eu\n"
          b"echo deploying\n"
          b"exit 0\n")

    lnk = bytearray(76)
    struct.pack_into("<I", lnk, 0, 0x4C)
    lnk[4:20] = bytes([0x01, 0x14, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
                       0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46])
    struct.pack_into("<I", lnk, 20, 0x0001 | 0x0002 | 0x0004 | 0x0020)
    struct.pack_into("<I", lnk, 24, 0x0020)
    ft = 133000000000000000
    struct.pack_into("<Q", lnk, 28, ft)
    struct.pack_into("<Q", lnk, 36, ft)
    struct.pack_into("<Q", lnk, 44, ft)
    struct.pack_into("<I", lnk, 52, 654321)
    struct.pack_into("<I", lnk, 56, 3)
    write("shortcut.lnk", bytes(lnk))

    write("objects.pack",
          b"PACK" + struct.pack(">II", 2, 137) + b"\x00" * 128
          + bytes(range(20)))

    mbr = bytearray(512)
    mbr[510:512] = b"\x55\xaa"
    gpt = bytearray(512)
    gpt[0:8] = b"EFI PART"
    struct.pack_into("<I", gpt, 8, 0x00010000)
    struct.pack_into("<I", gpt, 12, 92)
    struct.pack_into("<Q", gpt, 32, 1)
    struct.pack_into("<Q", gpt, 40, 34)
    struct.pack_into("<Q", gpt, 48, 20446)
    gpt[56:72] = bytes.fromhex("b1a2c3d4e5f60718293a4b5c6d7e8f90")
    struct.pack_into("<Q", gpt, 72, 2)
    struct.pack_into("<I", gpt, 80, 128)
    struct.pack_into("<I", gpt, 84, 128)
    write("disk.gpt", bytes(mbr) + bytes(gpt) + b"\x00" * 1024)


def optical_images():
    if not have("xorriso"):
        return
    srcdir = p("isoroot")
    os.makedirs(srcdir, exist_ok=True)
    with open(os.path.join(srcdir, "README.TXT"), "w") as f:
        f.write("fixture volume contents\n")
    with open(os.path.join(srcdir, "data.bin"), "wb") as f:
        f.write(b"\x00\x01\x02\x03" * 256)
    try:
        run(["xorriso", "-as", "mkisofs", "-quiet",
             "-V", "FIXTUREVOL",
             "-publisher", "Fixture Publisher Ltd",
             "-A", "Fixture ISO Writer 1.0",
             "-p", "Fixture Data Preparer",
             "-J", "-R",
             "-o", p("volume.iso"), srcdir])
        emit(p("volume.iso"))
    except subprocess.CalledProcessError:
        pass


def fat_image():
    bps, spc, reserved, nfats = 512, 4, 1, 2
    root_ent, fat_sz, tot_sec = 512, 64, 65536

    b = bytearray(bps * 8)
    b[0:3] = bytes([0xEB, 0x3C, 0x90])
    b[3:11] = b"FIXTURE1"
    struct.pack_into("<H", b, 11, bps)
    b[13] = spc
    struct.pack_into("<H", b, 14, reserved)
    b[16] = nfats
    struct.pack_into("<H", b, 17, root_ent)
    struct.pack_into("<H", b, 19, 0)
    b[21] = 0xF8
    struct.pack_into("<H", b, 22, fat_sz)
    struct.pack_into("<H", b, 24, 63)
    struct.pack_into("<H", b, 26, 255)
    struct.pack_into("<I", b, 28, 2048)
    struct.pack_into("<I", b, 32, tot_sec)
    b[36] = 0x80
    b[38] = 0x29
    struct.pack_into("<I", b, 39, 0x1A2B3C4D)
    b[43:54] = b"FIXTUREVOL "
    b[54:62] = b"FAT16   "
    b[510:512] = b"\x55\xaa"
    write("volume.fat.img", bytes(b))


def mbr_image():
    b = bytearray(512 * 4)
    b[0] = 0xFA
    b[1] = 0x33
    struct.pack_into("<I", b, 440, 0xC0FFEE01)

    parts = [
        (0x80, 0x0C, 2048, 204800),
        (0x00, 0x83, 206848, 409600),
        (0x00, 0x82, 616448, 65536),
    ]
    for i, (status, ptype, start, sectors) in enumerate(parts):
        off = 446 + i * 16
        b[off] = status
        b[off + 1:off + 4] = b"\xfe\xff\xff"
        b[off + 4] = ptype
        b[off + 5:off + 8] = b"\xfe\xff\xff"
        struct.pack_into("<I", b, off + 8, start)
        struct.pack_into("<I", b, off + 12, sectors)
    b[510:512] = b"\x55\xaa"
    write("disk.mbr.img", bytes(b))


def sparse_image():
    blk = 4096
    total_blocks = 64
    chunks = [(0xCAC1, 4), (0xCAC3, 56), (0xCAC2, 4)]

    hdr = struct.pack("<IHHHHIIII", 0xED26FF3A, 1, 0, 28, 12,
                      blk, total_blocks, len(chunks), 0)
    body = b""
    for ctype, nblocks in chunks:
        if ctype == 0xCAC1:
            payload = b"\xa5" * (nblocks * blk)
        elif ctype == 0xCAC2:
            payload = struct.pack("<I", 0xDEADBEEF)
        else:
            payload = b""
        body += struct.pack("<HHII", ctype, 0, nblocks, 12 + len(payload)) + payload
    write("system.sparse.img", hdr + body)


if __name__ == "__main__":
    os.makedirs(EXT, exist_ok=True)
    src = payload()
    compressors(src)
    archivers(src)
    disk_images()
    ext_filesystem()
    toolchain()
    certificates()
    python_artifacts()
    pillow_images()
    handcrafted()
    optical_images()
    fat_image()
    mbr_image()
    sparse_image()

    for m in sorted(made):
        print(f"{os.path.getsize(m):>10} bytes  {os.path.relpath(m, OUT)}")
    print(f"\n{len(made)} fixtures")
    sys.exit(0)
