#!/usr/bin/env python3
import os
import struct
import subprocess
import sys

from PIL import Image, ImageCms

OUT = os.path.dirname(os.path.abspath(__file__))


def p(name):
    return os.path.join(OUT, name)


def make_xmp_packet(title, creator, tool, keywords):
    kws = "".join(f"<rdf:li>{k}</rdf:li>" for k in keywords)
    return (
        '<?xpacket begin="﻿" id="W5M0MpCehiHzreSzNTczkc9d"?>'
        '<x:xmpmeta xmlns:x="adobe:ns:meta/" x:xmptk="Fixture Toolkit 1.0">'
        '<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">'
        '<rdf:Description rdf:about=""'
        ' xmlns:dc="http://purl.org/dc/elements/1.1/"'
        ' xmlns:xmp="http://ns.adobe.com/xap/1.0/"'
        ' xmlns:photoshop="http://ns.adobe.com/photoshop/1.0/"'
        f' xmp:CreatorTool="{tool}"'
        ' xmp:CreateDate="2026-08-14T09:30:00+01:00"'
        ' photoshop:City="Lisbon">'
        f'<dc:title><rdf:Alt><rdf:li xml:lang="x-default">{title}</rdf:li>'
        '</rdf:Alt></dc:title>'
        f'<dc:creator><rdf:Seq><rdf:li>{creator}</rdf:li></rdf:Seq></dc:creator>'
        f'<dc:subject><rdf:Bag>{kws}</rdf:Bag></dc:subject>'
        '<dc:rights><rdf:Alt><rdf:li xml:lang="x-default">'
        '&#169; 2026 Fixture &amp; Co.</rdf:li></rdf:Alt></dc:rights>'
        '</rdf:Description></rdf:RDF></x:xmpmeta>'
        '<?xpacket end="w"?>'
    ).encode("utf-8")


def iptc_dataset(dataset, value):
    v = value.encode("utf-8")
    return struct.pack(">BBBH", 0x1C, 2, dataset, len(v)) + v


def make_photoshop_irb():
    iptc = b"".join([
        iptc_dataset(5,   "Fixture Object Name"),
        iptc_dataset(25,  "alpha"),
        iptc_dataset(25,  "beta"),
        iptc_dataset(80,  "A. Photographer"),
        iptc_dataset(90,  "Lisbon"),
        iptc_dataset(101, "Portugal"),
        iptc_dataset(105, "Fixture Headline"),
        iptc_dataset(116, "(c) 2026 Fixture Co."),
        iptc_dataset(120, "A caption for the scanner to find."),
    ])
    if len(iptc) % 2:
        iptc += b"\x00"

    res = b"8BIM" + struct.pack(">H", 0x0404) + b"\x00\x00"
    res += struct.pack(">I", len(iptc)) + iptc

    resinfo = struct.pack(">IHHIHH", 300 << 16, 1, 1, 300 << 16, 1, 1)
    res += b"8BIM" + struct.pack(">H", 0x03ED) + b"\x00\x00"
    res += struct.pack(">I", len(resinfo)) + resinfo
    return res


def jpeg_with_everything():
    img = Image.new("RGB", (640, 480), (90, 140, 200))

    exif = Image.Exif()
    exif[0x010F] = "Fixture Cameras Inc."
    exif[0x0110] = "FX-1000"
    exif[0x0131] = "Fixture Firmware 2.1"
    exif[0x0132] = "2026:08:14 09:30:00"
    exif[0x8298] = "(c) 2026 Fixture Co."
    exif[0x013B] = "A. Photographer"

    srgb = ImageCms.createProfile("sRGB")
    icc = ImageCms.ImageCmsProfile(srgb).tobytes()

    path = p("full.jpg")
    img.save(path, "JPEG", quality=90, exif=exif.tobytes(), icc_profile=icc)

    with open(path, "rb") as f:
        data = f.read()

    xmp = b"http://ns.adobe.com/xap/1.0/\x00" + make_xmp_packet(
        "Fixture Title", "A. Photographer", "Fixture Suite 3.0",
        ["alpha", "beta", "gamma"])
    app1 = b"\xff\xe1" + struct.pack(">H", len(xmp) + 2) + xmp

    irb = b"Photoshop 3.0\x00" + make_photoshop_irb()
    app13 = b"\xff\xed" + struct.pack(">H", len(irb) + 2) + irb

    with open(path, "wb") as f:
        f.write(data[:2] + app1 + app13 + data[2:])
    return path


def eps_with_xmp():
    xmp = make_xmp_packet("Vector Artwork", "S. Designer",
                          "Fixture Illustrator 9", ["logo", "vector"])
    body = (b"%!PS-Adobe-3.0 EPSF-3.0\n"
            b"%%BoundingBox: 0 0 200 200\n"
            b"%%Creator: fixture\n"
            b"%%BeginXMP\n" + xmp + b"\n%%EndXMP\n"
            b"0 0 moveto 200 200 lineto stroke\n"
            b"%%EOF\n")
    path = p("artwork.eps")
    with open(path, "wb") as f:
        f.write(body)
    return path


def png_plain():
    path = p("plain.png")
    Image.new("RGB", (32, 32), (10, 20, 30)).save(path)
    return path


def mp3_tagged():
    path = p("tagged.mp3")
    subprocess.run([
        "ffmpeg", "-y", "-loglevel", "error",
        "-f", "lavfi", "-i", "sine=frequency=440:duration=1",
        "-metadata", "title=Fixture Song",
        "-metadata", "artist=The Fixtures",
        "-metadata", "album=Test Signals",
        "-metadata", "date=2026",
        "-metadata", "genre=Electronic",
        "-id3v2_version", "3",
        path,
    ], check=True)
    return path


def text_plain():
    path = p("notes.txt")
    with open(path, "w") as f:
        f.write("just some text, no magic bytes, no embedded metadata\n")
    return path


def empty_file():
    path = p("empty.bin")
    open(path, "wb").close()
    return path


if __name__ == "__main__":
    made = [
        jpeg_with_everything(),
        eps_with_xmp(),
        png_plain(),
        mp3_tagged(),
        text_plain(),
        empty_file(),
    ]
    for m in made:
        print(f"{os.path.getsize(m):>9} bytes  {os.path.relpath(m, OUT)}")
    sys.exit(0)
