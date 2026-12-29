#!/usr/bin/env python3
"""Playcat Sprite asset generator: PNG -> XBM C arrays + SpriteAsset definition.

Output layout contract (design doc sections 3/4/5):
  - row-major, one byte = 8 horizontally adjacent pixels, LSB = leftmost pixel
  - each row independently padded to a byte boundary
  - frames stored consecutively; PLUS layout interleaves [bmp|mask] per frame

Three layouts:
  plain : bitmap only                        -> ASSET_PLAIN
  mask  : bitmap + separate mask array       -> ASSET_EXTERNAL_MASK
  plus  : bitmap and mask interleaved        -> ASSET_PLUS_MASK

Mask source: the image alpha channel (alpha < 128 -> mask bit 0, i.e. that
pixel never touches the destination). Without an alpha channel the mask is
fully opaque (all bits set).

Frames: either a single PNG with frames stacked vertically (--frames N, frame
height = image height / N) or multiple --input paths in order.

Usage:
  python gen_assets.py --input walk.png --frames 4 --name playerWalk \
      --layout plain --duration 120 --out player_walk.h
  python gen_assets.py --input f0.png f1.png --name spin --layout plus

Requires Pillow: pip install pillow
"""

import argparse
import re
import sys

try:
    from PIL import Image
except ImportError:  # pragma: no cover
    sys.exit("gen_assets.py requires Pillow: pip install pillow")


def image_to_planes(img):
    """Return (w, h, bitmap_bytes, mask_bytes) for one frame.

    bitmap bit = 1 for pixels with luminance > 127.
    mask bit    = 1 for pixels with alpha >= 128 (opaque), or 1 for all
                  pixels when the image has no alpha channel.
    """
    img = img.convert("RGBA")
    w, h = img.size
    bpr = (w + 7) // 8
    bmp = bytearray(bpr * h)
    msk = bytearray(bpr * h)
    px = img.load()
    for y in range(h):
        row = y * bpr
        for x in range(w):
            r, g, b, a = px[x, y]
            if (r * 299 + g * 587 + b * 114) // 1000 > 127:
                bmp[row + (x >> 3)] |= 1 << (x & 7)
            if a >= 128:
                msk[row + (x >> 3)] |= 1 << (x & 7)
    return w, h, bmp, msk


def fmt_array(data, per_line=12):
    lines = []
    for i in range(0, len(data), per_line):
        lines.append("    " + ", ".join("0x%02X" % b for b in data[i:i + per_line]) + ",")
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser(description="Playcat Sprite asset generator")
    ap.add_argument("--input", nargs="+", required=True,
                    help="input PNG file(s); several files = frames in order")
    ap.add_argument("--frames", type=int, default=0,
                    help="stacked-frames mode: split the single input into N frames")
    ap.add_argument("--name", required=True, help="C identifier for the asset")
    ap.add_argument("--layout", choices=["plain", "mask", "plus"], default="plain")
    ap.add_argument("--duration", type=int, default=120,
                    help="default frame duration in ms (SpriteAsset.frameDuration)")
    ap.add_argument("--out", default=None, help="output header file (default: <name>.h)")
    args = ap.parse_args()

    # Fail fast before any image is read: the generated SpriteAsset stores
    # size/count in uint8_t and duration in uint16_t, so out-of-range values
    # would otherwise surface as an unrelated C++ narrowing error.
    if not re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", args.name):
        sys.exit("error: --name %r is not a valid C identifier "
                 "(must match [A-Za-z_][A-Za-z0-9_]*)" % args.name)
    if not (1 <= args.duration <= 65535):
        sys.exit("error: --duration %d out of range (must be 1..65535, uint16_t)"
                 % args.duration)

    # Collect frames
    frames = []  # list of (w, h, bmp, msk)
    if args.frames > 0:
        if len(args.input) != 1:
            sys.exit("error: --frames expects exactly one --input file")
        img = Image.open(args.input[0])
        w, total_h = img.size
        if total_h % args.frames != 0 or total_h // args.frames == 0:
            sys.exit("error: image height %d is not divisible by --frames %d"
                     % (total_h, args.frames))
        fh = total_h // args.frames
        for i in range(args.frames):
            frames.append(image_to_planes(img.crop((0, i * fh, w, (i + 1) * fh))))
    else:
        for path in args.input:
            frames.append(image_to_planes(Image.open(path)))

    if not frames:
        sys.exit("error: no frames")

    sizes = {(f[0], f[1]) for f in frames}
    if len(sizes) != 1:
        sys.exit("error: all frames must have the same size, got %r" % (sizes,))
    w, h = frames[0][0], frames[0][1]
    count = len(frames)

    if not (1 <= w <= 255 and 1 <= h <= 255):
        sys.exit("error: frame size %dx%d out of range (width and height must "
                 "be 1..255, uint8_t)" % (w, h))
    if count > 255:
        sys.exit("error: frame count %d out of range (must be 1..255, uint8_t)"
                 % count)

    # Compose output arrays according to the layout
    if args.layout == "plus":
        bmp = bytearray()
        for (_, _, fb, fm) in frames:
            bmp += fb + fm
        bmp_name = "%s_data" % args.name
        mask_name = bmp_name
        mask_decl = None
        layout_enum = "ASSET_PLUS_MASK"
    elif args.layout == "mask":
        bmp = bytearray().join(f[2] for f in frames)
        msk = bytearray().join(f[3] for f in frames)
        bmp_name = "%s_bitmap" % args.name
        mask_name = "%s_mask" % args.name
        mask_decl = "const uint8_t PS_PROGMEM %s[] = {\n%s\n};\n" % (
            mask_name, fmt_array(msk))
        layout_enum = "ASSET_EXTERNAL_MASK"
    else:  # plain
        bmp = bytearray().join(f[2] for f in frames)
        bmp_name = "%s_bitmap" % args.name
        mask_name = "nullptr"
        mask_decl = None
        layout_enum = "ASSET_PLAIN"

    fields = ["    %d," % w, "    %d," % h, "    %d," % count,
              "    %s," % layout_enum, "    %s," % bmp_name,
              "    %s," % mask_name, "    %d" % args.duration]

    out = f"""\
/* Auto-generated by PlaycatSprite/tools/gen_assets.py -- DO NOT EDIT. */
#pragma once
#include <stdint.h>

#if defined(ARDUINO)
#include <pgmspace.h>
#define PS_PROGMEM PROGMEM
#else
#define PS_PROGMEM
#endif

#include "SpriteAsset.h"

/* {w}x{h}, {count} frame(s), layout {layout_enum} (row-major XBM, LSB-first) */
const uint8_t PS_PROGMEM {bmp_name}[] = {{
{fmt_array(bmp)}
}};
{mask_decl if mask_decl else ""}
const SpriteAsset {args.name} = {{
{chr(10).join(fields)}
}};
"""

    dest = args.out if args.out else "%s.h" % args.name
    with open(dest, "w", encoding="utf-8") as f:
        f.write(out)
    print("wrote %s: %dx%d, %d frame(s), layout=%s" % (dest, w, h, count, layout_enum))


if __name__ == "__main__":
    main()
