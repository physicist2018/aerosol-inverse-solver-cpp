#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generates application icons for macOS (.icns), Windows (.ico) and Linux
(PNG set in the hicolor layout).

Only the GUI and WebView front-ends have icons. The script is intentionally
macOS-only because QuickLook renders the SVG; the generated binary assets are
committed, so normal builds do not require Python or macOS tools.

Usage:
    python3 tools/make_icons.py [--only gui|webview]

Outputs:
    icons/macos/csolve-<name>.icns
    icons/windows/csolve-<name>.ico
    icons/linux/hicolor/<size>x<size>/apps/<icon_base>.png
"""

import argparse
import glob
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# macOS icon grid: an 824x824 rounded square centred in a 1024x1024 canvas.
CANVAS = 1024
RECT = (100, 100, 924, 924)
RADIUS = 185

ICONS = {
    "gui": {
        "svg": os.path.join(ROOT, "gui", "csolve-icon.svg"),
        "name": "csolve-gui",
        "icon_base": "aerosol-inverse-solver-cpp-gui",
    },
    "webview": {
        "svg": os.path.join(ROOT, "icons", "src", "csolve-webview.svg"),
        "name": "csolve-webview",
        "icon_base": "aerosol-inverse-solver-cpp-webview",
    },
}

ICO_SIZES = (16, 24, 32, 48, 64, 128, 256)
LINUX_SIZES = (16, 24, 32, 48, 64, 128, 256, 512)


def decode_png(path):
    """Decodes an 8-bit, non-interlaced RGB/RGBA PNG into RGBA pixels."""
    data = open(path, "rb").read()
    width, height = struct.unpack(">II", data[16:24])
    depth, color, interlace = data[24], data[25], data[28]
    if depth != 8 or color not in (2, 6) or interlace != 0:
        raise SystemExit("expected 8-bit RGB/RGBA PNG, got depth=%d color=%d"
                         % (depth, color))
    channels = 4 if color == 6 else 3
    pos, idat = 8, b""
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IDAT":
            idat += chunk
    raw = zlib.decompress(idat)
    stride = width * channels
    pixels = bytearray()
    prev = bytearray(stride)
    i = 0
    for _ in range(height):
        filt = raw[i]
        i += 1
        line = bytearray(raw[i:i + stride])
        i += stride
        if filt == 1:
            for x in range(channels, stride):
                line[x] = (line[x] + line[x - channels]) & 255
        elif filt == 2:
            for x in range(stride):
                line[x] = (line[x] + prev[x]) & 255
        elif filt == 3:
            for x in range(stride):
                a = line[x - channels] if x >= channels else 0
                line[x] = (line[x] + ((a + prev[x]) >> 1)) & 255
        elif filt == 4:
            for x in range(stride):
                a = line[x - channels] if x >= channels else 0
                b = prev[x]
                c = prev[x - channels] if x >= channels else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[x] = (line[x] + pred) & 255
        elif filt != 0:
            raise SystemExit("unsupported PNG filter %d" % filt)
        if channels == 4:
            pixels += line
        else:
            for x in range(width):
                pixels += line[x * 3:x * 3 + 3] + b"\xff"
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
    with open(path, "wb") as f:
        f.write(out)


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
    """Background gradient colour at row y (matches the SVGs)."""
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


def render_svg(svg, out_dir):
    subprocess.run(["qlmanage", "-t", "-s", str(CANVAS), "-o", out_dir, svg],
                   check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    matches = glob.glob(os.path.join(out_dir, "*.png"))
    if not matches:
        raise SystemExit("qlmanage produced no preview for %s" % svg)
    return matches[0]


def prepare_base(svg, tmp):
    render_dir = os.path.join(tmp, "render")
    os.makedirs(render_dir)
    png = render_svg(svg, render_dir)
    width, height, pixels = decode_png(png)
    if (width, height) != (CANVAS, CANVAS):
        raise SystemExit("unexpected preview size %dx%d" % (width, height))
    mask_corners(width, height, pixels)
    base = os.path.join(tmp, "base.png")
    encode_png(base, width, height, pixels)
    return base


def resize(base, size, out_dir, name):
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, name)
    subprocess.run(["sips", "-z", str(size), str(size), base, "--out", out],
                   check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    return out


def write_icns(base, out_icns, tmp):
    iconset = os.path.join(tmp, "icon.iconset")
    os.makedirs(iconset)
    for size in (16, 32, 128, 256, 512):
        for scale in (1, 2):
            px = size * scale
            name = "icon_%dx%d%s.png" % (size, size, "@2x" if scale == 2 else "")
            resize(base, px, iconset, name)
    os.makedirs(os.path.dirname(out_icns), exist_ok=True)
    subprocess.run(["iconutil", "-c", "icns", iconset, "-o", out_icns],
                   check=True, stdout=subprocess.DEVNULL)
    print("wrote", os.path.relpath(out_icns, ROOT))


def ico_entry(width, height, pixels):
    """Builds one 32-bpp BMP icon image (with an empty AND mask)."""
    header = struct.pack("<IiiHHIIiiII", 40, width, height * 2, 1, 32, 0,
                         width * height * 4, 0, 0, 0, 0)
    rows = []
    for y in range(height - 1, -1, -1):
        row = bytearray()
        for x in range(width):
            i = (y * width + x) * 4
            r, g, b, a = pixels[i:i + 4]
            row += bytes((b, g, r, a))
        rows.append(bytes(row))
    mask_row_size = ((width + 31) // 32) * 4
    mask = bytes(mask_row_size) * height
    return header + b"".join(rows) + mask


def write_ico(base, out_ico, tmp):
    images = []
    for size in ICO_SIZES:
        png = resize(base, size, os.path.join(tmp, "ico"),
                     "%dx%d.png" % (size, size))
        width, height, pixels = decode_png(png)
        images.append((size, ico_entry(width, height, pixels)))

    count = len(images)
    offset = 6 + 16 * count
    directory = bytearray(struct.pack("<HHH", 0, 1, count))
    body = bytearray()
    for size, data in images:
        wh = 0 if size >= 256 else size
        directory += struct.pack("<BBBBHHII", wh, wh, 0, 0, 1, 32,
                                 len(data), offset + len(body))
        body += data

    os.makedirs(os.path.dirname(out_ico), exist_ok=True)
    with open(out_ico, "wb") as f:
        f.write(bytes(directory) + bytes(body))
    print("wrote", os.path.relpath(out_ico, ROOT))


def write_linux_pngs(base, icon_base, tmp):
    for size in LINUX_SIZES:
        out_dir = os.path.join(ROOT, "icons", "linux", "hicolor",
                               "%dx%d" % (size, size), "apps")
        png = resize(base, size, os.path.join(tmp, "linux"),
                     "%dx%d.png" % (size, size))
        os.makedirs(out_dir, exist_ok=True)
        shutil.copyfile(png, os.path.join(out_dir, icon_base + ".png"))
    print("wrote Linux PNG set for", icon_base)


def build(key):
    spec = ICONS[key]
    if not os.path.exists(spec["svg"]):
        raise SystemExit("missing SVG: %s" % spec["svg"])
    with tempfile.TemporaryDirectory() as tmp:
        base = prepare_base(spec["svg"], tmp)
        write_icns(base,
                   os.path.join(ROOT, "icons", "macos", spec["name"] + ".icns"),
                   tmp)
        write_ico(base,
                  os.path.join(ROOT, "icons", "windows", spec["name"] + ".ico"),
                  tmp)
        write_linux_pngs(base, spec["icon_base"], tmp)


def main():
    if sys.platform != "darwin":
        raise SystemExit("icon generation requires macOS (qlmanage/sips/iconutil)")

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--only", choices=sorted(ICONS),
                        help="generate a single icon set")
    args = parser.parse_args()

    for key in ([args.only] if args.only else sorted(ICONS)):
        build(key)


if __name__ == "__main__":
    main()
