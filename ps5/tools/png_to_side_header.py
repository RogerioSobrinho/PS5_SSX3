#!/usr/bin/env python3
"""Convert the original placeholder side-bar PNG to a C header for vkr.c.

Usage: python3 ps5/tools/png_to_side_header.py INPUT.png OUTPUT.h

The PNG must be 8-bit RGBA, non-interlaced. The build generates OUTPUT.h in
the private work tree; no generated file is kept in the source repository.
"""
from pathlib import Path
import struct
import sys
import zlib

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


def paeth(a, b, c):
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def read_png_rgba(path):
    data = Path(path).read_bytes()
    if not data.startswith(PNG_SIGNATURE):
        raise ValueError("not a PNG file")
    pos = len(PNG_SIGNATURE)
    idat = bytearray()
    width = height = None
    while pos < len(data):
        if pos + 12 > len(data):
            raise ValueError("truncated PNG chunk")
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        payload = data[pos + 8:pos + 8 + length]
        stored_crc, = struct.unpack(">I", data[pos + 8 + length:pos + 12 + length])
        if zlib.crc32(kind + payload) & 0xffffffff != stored_crc:
            raise ValueError("bad PNG chunk CRC")
        pos += 12 + length
        if kind == b"IHDR":
            width, height, depth, color, compression, filter_method, interlace = struct.unpack(">IIBBBBB", payload)
            if depth != 8 or color != 6 or compression != 0 or filter_method != 0 or interlace != 0:
                raise ValueError("expected an 8-bit RGBA non-interlaced PNG")
        elif kind == b"IDAT":
            idat.extend(payload)
        elif kind == b"IEND":
            break
    if width is None or height is None:
        raise ValueError("missing PNG IHDR")
    raw = zlib.decompress(bytes(idat))
    stride = width * 4
    if len(raw) != height * (stride + 1):
        raise ValueError("unexpected PNG image data size")
    rows = []
    previous = bytearray(stride)
    offset = 0
    for _ in range(height):
        method = raw[offset]
        line = bytearray(raw[offset + 1:offset + 1 + stride])
        offset += stride + 1
        if method == 1:
            for i in range(stride):
                line[i] = (line[i] + (line[i - 4] if i >= 4 else 0)) & 255
        elif method == 2:
            for i in range(stride):
                line[i] = (line[i] + previous[i]) & 255
        elif method == 3:
            for i in range(stride):
                a = line[i - 4] if i >= 4 else 0
                line[i] = (line[i] + ((a + previous[i]) >> 1)) & 255
        elif method == 4:
            for i in range(stride):
                a = line[i - 4] if i >= 4 else 0
                b = previous[i]
                c = previous[i - 4] if i >= 4 else 0
                line[i] = (line[i] + paeth(a, b, c)) & 255
        elif method != 0:
            raise ValueError(f"unsupported PNG filter {method}")
        rows.append(bytes(line))
        previous = line
    rgba = b"".join(rows)
    bgra = bytearray(len(rgba))
    bgra[0::4] = rgba[2::4]
    bgra[1::4] = rgba[1::4]
    bgra[2::4] = rgba[0::4]
    bgra[3::4] = rgba[3::4]
    return width, height, bytes(bgra)


def write_header(png_path, header_path):
    width, height, bgra = read_png_rgba(png_path)
    lines = [
        "/* Generated from ps5/assets/sidebar.png by ps5/tools/png_to_side_header.py.",
        " * Original placeholder side-bar art for SSX 3 for PlayStation 5; no game art. */",
        "#ifndef SSX3_ICON_SIDE_H",
        "#define SSX3_ICON_SIDE_H",
        f"#define SSX3_ICON_W {width}",
        f"#define SSX3_ICON_H {height}",
        f"static const unsigned char ssx3_icon_rgba[{len(bgra)}] = {{",
    ]
    for i in range(0, len(bgra), 16):
        lines.append("  " + ",".join(str(b) for b in bgra[i:i + 16]) + ",")
    lines += ["};", "#endif", ""]
    Path(header_path).write_text("\n".join(lines), encoding="ascii")
    print(f"{header_path}: {width}x{height} BGRA, {len(bgra)} bytes")


def main():
    if len(sys.argv) != 3:
        print("usage: png_to_side_header.py INPUT.png OUTPUT.h", file=sys.stderr)
        return 2
    write_header(sys.argv[1], sys.argv[2])
    return 0


if __name__ == "__main__":
    sys.exit(main())
