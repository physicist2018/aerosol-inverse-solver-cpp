#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Legacy generator for gui/csolve.icns from gui/csolve-icon.svg on macOS.

Prefer tools/make_icons.py, which emits .icns/.ico/PNG for both the GUI and
the WebView targets.

QuickLook renders the SVG onto an opaque white page, so the corners outside the
rounded square are masked to transparency here before the iconset is produced.
Requires macOS tools: qlmanage, sips, iconutil.
"""

import glob
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SVG = os.path.join(ROOT, "gui", "csolve-icon.svg")
ICNS = os.path.join(ROOT, "gui", "csolve.icns")

# macOS icon grid: an 824x824 rounded square centred in a 1024x1024 canvas.
CANVAS = 1024
RECT = (100, 100, 924, 924)
RADIUS = 185


def decode_png(path):
    data = open(path, "rb").read()
    width, height = struct.unpack(">II", data[16:24])
    depth, color, interlace = data[24], data[25], data[28]
    if depth != 8 or color != 6 or interlace != 0:
        raise SystemExit("expected 8-bit RGBA PNG from qlmanage")
    pos, idat = 8, b""
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IDAT":
            idat += chunk
    raw = zlib.decompress(idat)
    stride = width * 4
    pixels = bytearray()
    prev = bytearray(stride)
    i = 0
    for _ in range(height):
        filt = raw[i]
        i += 1
        line = bytearray(raw[i:i + stride])
        i += stride
        if filt == 1:
            for x in range(4, stride):
                line[x] = (line[x] + line[x - 4]) & 255
        elif filt == 2:
            for x in range(stride):
                line[x] = (line[x] + prev[x]) & 255
        elif filt == 3:
            for x in range(stride):
                a = line[x - 4] if x >= 4 else 0
                line[x] = (line[x] + ((a + prev[x]) >> 1)) & 255
        elif filt == 4:
            for x in range(stride):
                a = line[x - 4] if x >= 4 else 0
                b = prev[x]
                c = prev[x - 4] if x >= 4 else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[x] = (line[x] + pred) & 255
        elif filt != 0:
            raise SystemExit("unsupported PNG filter %d" % filt)
        pixels += line
        prev = line
    return width, height, pixels


def encode_png(path, width, height, pixels):
    def chunk(kind, body):
        return (struct.pack(">I", len(body)) + kind + body +
                struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF))

    stride = width * 4
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        raw += pixels[y * stride:(y + 1) * stride]
    out = b"\x89PNG\r\n\x1a\n"
    out += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
    out += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    out += chunk(b"IEND", b"")
    open(path, "wb").write(out)


def squircle_coverage(x, y):
    """Anti-aliased coverage of the rounded square at pixel (x, y)."""
    x0, y0, x1, y1 = RECT
    r = RADIUS
    px = x + 0.5
    py = y + 0.5
    dx = max(x0 + r - px, 0.0, px - (x1 - r))
    dy = max(y0 + r - py, 0.0, py - (y1 - r))
    dist = (dx * dx + dy * dy) ** 0.5 - r
    return min(max(0.5 - dist, 0.0), 1.0)


def gradient(y):
    """Background gradient colour at row y (matches the SVG)."""
    t = min(max((y - RECT[1]) / (RECT[3] - RECT[1]), 0.0), 1.0)
    top, bottom = (0x24, 0x35, 0x53), (0x0C, 0x14, 0x20)
    return tuple(round(a + (b - a) * t) for a, b in zip(top, bottom))


def mask_corners(width, height, pixels):
    for y in range(height):
        for x in range(width):
            i = (y * width + x) * 4
            cov = squircle_coverage(x, y)
            if cov >= 1.0:
                pixels[i + 3] = 255
            elif cov <= 0.0:
                pixels[i + 3] = 0
            else:
                # Re-colour the edge so the white page does not fringe it.
                r, g, b = gradient(y)
                pixels[i], pixels[i + 1], pixels[i + 2] = r, g, b
                pixels[i + 3] = round(255 * cov)


def render(svg, out_dir):
    subprocess.run(["qlmanage", "-t", "-s", str(CANVAS), "-o", out_dir, svg],
                   check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    matches = glob.glob(os.path.join(out_dir, "*.png"))
    if not matches:
        raise SystemExit("qlmanage produced no preview")
    return matches[0]


def main():
    if sys.platform != "darwin":
        raise SystemExit("icon generation requires macOS")
    with tempfile.TemporaryDirectory() as tmp:
        png = render(SVG, tmp)
        width, height, pixels = decode_png(png)
        if (width, height) != (CANVAS, CANVAS):
            raise SystemExit("unexpected preview size %dx%d" % (width, height))
        mask_corners(width, height, pixels)

        iconset = os.path.join(tmp, "csolve.iconset")
        os.makedirs(iconset)
        base = os.path.join(tmp, "base.png")
        encode_png(base, width, height, pixels)
        for size in (16, 32, 128, 256, 512):
            for scale in (1, 2):
                px = size * scale
                name = ("icon_%dx%d%s.png" % (size, size,
                                              "@2x" if scale == 2 else ""))
                subprocess.run(["sips", "-z", str(px), str(px), base,
                                "--out", os.path.join(iconset, name)],
                               check=True, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
        subprocess.run(["iconutil", "-c", "icns", iconset, "-o", ICNS],
                       check=True, stdout=subprocess.DEVNULL)
    print("wrote", os.path.relpath(ICNS, ROOT))


if __name__ == "__main__":
    main()
