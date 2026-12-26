#!/usr/bin/env python3
"""Pre-renders the digit-style fonts into resources/fonts/<name>.bin for src/c/main.c.

Each font is rendered at the few sizes the face uses (one "group" per screen area), with
4-level anti-aliasing (2 bits per pixel), so the watch only has to copy pixels: no font
engine, and positions are exact. Every glyph bitmap is the group's height H, from the top
of the reference glyph ("8" for digits, "M" for letters) down to the baseline. A group's
size is fixed by its widest possible text, so it never changes with the value shown.

Fonts (SIL Open Font License 1.1, from https://github.com/google/fonts/tree/main/ofl):
    bebasneue/BebasNeue-Regular.ttf; teko/Teko[wght].ttf; and
    oxanium/Oxanium[wght].ttf, which lends its letters (LABEL_FONT);
    chakrapetch/ChakraPetch-SemiBold.ttf for the bezels' text and barlowsemicondensed/
    BarlowSemiCondensed-Bold.ttf for the indicator labels (bezel.bin, see BEZEL_GROUPS).
Usage (needs Pillow; give them all, as they borrow from each other):
    python3 tools/gen_fonts.py BebasNeue-Regular.ttf Teko*.ttf Oxanium*.ttf ChakraPetch-SemiBold.ttf \
        BarlowSemiCondensed-Bold.ttf

File format (all offsets absolute, little-endian):
    "LF" 1 <groups>, then per group: H, count, table offset (2 bytes);
    each table entry: char, width, advance, left bearing (signed), bitmap offset (2 bytes);
    bitmaps: H rows of ceil(width * 2 / 8) bytes, 2 bits per pixel, first pixel in the high bits.
"""
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SUPER = 4  # supersampling for the anti-aliasing
MIN_SQUEEZE = 0.8
DIGITS = "0123456789"
WEEKDAYS = ["SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"]
# The groups, in the order main.c expects (FontGroup): characters, reference glyph, height,
# and the widest texts (their ink) with the room they get. Too wide, a group is first narrowed
# (down to MIN_SQUEEZE of its width), then made smaller.
GROUPS = [
    ("time", DIGITS + ":", "8", 74, [(d, 43) for d in DIGITS]),
    # (Also the day of the month beside it, at the same size: "MON 05" must fit before the weather.)
    ("weekday", "ADEFHIMNORSTUW" + DIGITS, "M", 24, [(w, 64) for w in WEEKDAYS] + [("WED30", 92)]),
    ("date", DIGITS + "-", "8", 26, [("00", 30), ("00-00", 110)]),
    ("range", DIGITS + "-", "8", 30, [("88", 34)]),  # (100 and up, or below zero, runs further left)
    ("label", "BCDEFGHILMOPSTU", "M", 10, [("MUTE", 36), ("FULL", 36), ("CHG", 37), ("DST", 35)]),
]
# Output name -> (the start of its file's name, its variable-font axis settings, or None).
# The digit style fonts (Bebas Neue, Teko) are condensed enough to fill the 7-segment digits' cells.
FONTS = {
    "bebas": ("bebasneue", None),
    "teko": ("teko", {"Weight": 600}),
    "oxanium": ("oxanium", {"Weight": 700}),  # only lends its letters, below
    "chakrapetch": ("chakrapetch", None),      # the bezels' font
    "barlow": ("barlowsemicondensed", None),    # the indicator labels' (BEZEL_GROUPS)
}
OUTPUT = ["bebas", "teko", "technical"]  # the digit style fonts, in RESOURCE_ID order (package.json)
DRAWN = "technical"  # (not a font file: drawn here, see strokes())
# The small indicator labels: condensed letters are hard to read at 10 px, so they all come
# from Oxanium.
LABEL_FONT = {name: "oxanium" for name in OUTPUT}
# Characters taken from another font (none at the moment): {output name: {char: font}}.
CHAR_FONT = {}
# bezel.bin: the top and bottom bezels' text (main.c's BezelGroup), capitals 13 (and 11, 9, 10) px tall,
# with every character an upper-cased custom text may use (anything else falls back to the
# system font). Its glyphs also reach below the baseline (commas, brackets).
BEZEL_FONT = "chakrapetch"
BEZEL_CHARS = "".join(chr(c) for c in range(0x20, 0x60))
# (The second size is for texts too long for 13 px; the third, digits only, for the phone's
# battery level in the top bezel's middle; the fourth for the indicator labels of the styles
# without a font of their own, e.g. BT, CHG, 40%.)
# (A group may name its own font: the labels are a condensed one, to fit the small pills.)
BEZEL_GROUPS = [("normal", BEZEL_CHARS, "H", 13), ("small", BEZEL_CHARS, "H", 11),
                ("tiny", "0123456789", "H", 9), ("label", "BCDFGHLMPSTU0123456789%-", "H", 10, "barlow")]


def load(path, size, axes):
    font = ImageFont.truetype(str(path), size)
    if axes:
        names = [a["name"].decode() if isinstance(a["name"], bytes) else a["name"]
                 for a in font.get_variation_axes()]
        font.set_variation_by_axes([axes.get(n, a["default"])
                                    for n, a in zip(names, font.get_variation_axes())])
    return font


def render_group(path, axes, chars, ref, height, fits, below=False):
    # Size: the reference glyph `height` px tall, then smaller while a sample is too wide.
    probe = load(path, 1000, axes)
    ref_h = probe.getbbox(ref, anchor="ls")
    ref_h = -ref_h[1]  # height above the baseline
    size = 1000 * height * SUPER / ref_h
    font = load(path, round(size), axes)
    ratio = max((font.getbbox(t)[2] - font.getbbox(t)[0]) / SUPER / room for t, room in fits)
    sx = 1.0
    if ratio > 1:
        sx = max(1 / ratio, MIN_SQUEEZE)
        if ratio * sx > 1:
            size /= ratio * sx
            font = load(path, round(size), axes)
    top = -font.getbbox(ref, anchor="ls")[1]          # reference top, above the baseline
    h = round(top / SUPER)
    # Rows below the baseline (`below`: as many as the deepest character needs), then the height.
    d = -(-max(font.getbbox(ch, anchor="ls")[3] for ch in chars) // SUPER) if below else 0
    h_all = h + max(d, 0)
    glyphs = []
    for ch in chars:
        adv = font.getlength(ch)
        pad = SUPER * 8
        img = Image.new("L", (int(adv) + 2 * pad, h_all * SUPER), 0)
        ImageDraw.Draw(img).text((pad, h * SUPER), ch, font=font, fill=255, anchor="ls")
        if ch == ":" and height == GROUPS[0][3]:
            # A clock's colon is centred on the digits, not sitting on the baseline.
            box = img.getbbox()
            if box:
                ink = img.crop(box)
                img = Image.new("L", img.size, 0)
                img.paste(ink, (box[0], (img.height - ink.height) // 2))
        if sx != 1.0:
            img = img.resize((round(img.width * sx), img.height), Image.LANCZOS)
        box = img.getbbox() or (pad, 0, pad + 1, 1)
        x0 = box[0] - box[0] % SUPER
        x1 = box[2] + (-box[2]) % SUPER
        small = img.crop((x0, 0, x1, h_all * SUPER)).reduce(SUPER)  # box-average down-sampling
        w = small.width
        levels = [min(3, (v + 42) // 85) for v in small.tobytes()]
        rows = []
        for y in range(h_all):
            row = bytearray((w * 2 + 7) // 8)
            for x in range(w):
                row[x >> 2] |= levels[y * w + x] << (6 - 2 * (x & 3))
            rows.append(bytes(row))
        lsb = round((x0 - pad * sx) / SUPER)
        glyphs.append((ch, w, round(adv * sx / SUPER), lsb, b"".join(rows)))
    return h_all, glyphs


# The Technical style: our own digits and capitals, one stroke weight throughout, with cut corners and
# rounded ends, a slashed 0 and a wide foot on the 1. (For each group: the glyphs' width, the
# stroke, and the room between glyphs, in pixels; their height is the group's. The weekday's digits are
# for what doesn't fit in the larger ones, such as a heart rate over 99.)
STROKES = {"time": (37, 8, 6), "weekday": (16, 3, 3), "digits": (9, 3, 2), "date": (11, 3, 2), "range": (13, 3, 2)}


def strokes(ch, x, y, c, px):
    """The centre lines of `ch` in a box x by y (y down), its corners cut by c. Straight strokes inside
    the box start on whole pixels (px), so that they are drawn sharp."""
    snap = lambda v: round(v / px) * px
    m, a = snap(0.47 * y), 0.16 * y      # the middle; how far the open ends of 2, 3, 5 hang down
    half, stem, bar, low = snap(0.5 * x), snap(0.74 * x), snap(0.68 * y), snap(0.6 * y)
    top = [(0, a), (0, c), (c, 0), (x - c, 0), (x, c)]
    bowl = [(x - c, m), (x, m + c), (x, y - c), (x - c, y), (c, y), (0, y - c)]
    ring = [(c, 0), (x - c, 0), (x, c), (x, y - c), (x - c, y), (c, y), (0, y - c), (0, c), (c, 0)]
    waist = snap(0.43 * y)               # the top of the bowl of 6
    six = [[(0.62 * x, 0), (0, 0.54 * y), (0, y - c), (c, y), (x - c, y), (x, y - c), (x, waist + c),
            (x - c, waist), (0.15 * x, waist)]]
    n = 0.55 * c                         # the waist of 3 and 8, and the foot of 2: cut less
    return {
        "0": [ring, [(0, 0.72 * y), (x, 0.28 * y)]],
        "1": [[(0.04 * x, 0), (half, 0), (half, y)], [(0, y), (x, y)]],
        "2": [top + [(x, 0.32 * y), (x - 0.7 * c, 0.42 * y), (0.7 * c, 0.6 * y), (0, 0.7 * y), (0, y), (x, y)]],
        "3": [top + [(x, m - n), (x - n, m), (x, m + n), (x, y - c), (x - c, y), (c, y), (0, y - c), (0, y - a)],
              [(0.32 * x, m), (x - n, m)]],
        "4": [[(0.55 * x, 0), (0, bar), (x, bar)], [(stem, 0.42 * y), (stem, y)]],
        "5": [[(x, 0), (0, 0), (0, m)] + bowl + [(0, y - a)]],
        "6": six,
        "7": [[(0, 0), (x, 0), (x, 0.24 * y), (snap(0.45 * x), 0.76 * y), (snap(0.45 * x), y)]],
        "8": [[(c, 0), (x - c, 0), (x, c), (x, m - n), (x - n, m), (n, m), (0, m - n), (0, c), (c, 0)],
              [(n, m), (0, m + n), (0, y - c), (c, y), (x - c, y), (x, y - c), (x, m + n), (x - n, m)]],
        "9": [[(x - px, y - py) for px, py in line] for line in six],
        "-": [[(0.1 * x, m), (0.9 * x, m)]],
        "A": [[(0, y), (0, c), (c, 0), (x - c, 0), (x, c), (x, y)], [(0, low), (x, low)]],
        "D": [[(0, 0), (x - c, 0), (x, c), (x, y - c), (x - c, y), (0, y), (0, 0)]],
        "E": [[(x, 0), (0, 0), (0, y), (x, y)], [(0, m), (0.8 * x, m)]],
        "F": [[(x, 0), (0, 0), (0, y)], [(0, m), (0.8 * x, m)]],
        "H": [[(0, 0), (0, y)], [(x, 0), (x, y)], [(0, m), (x, m)]],
        "I": [[(0.1 * x, 0), (0.9 * x, 0)], [(0.1 * x, y), (0.9 * x, y)], [(half, 0), (half, y)]],
        "M": [[(0, y), (0, 0), (0.5 * x, 0.42 * y), (x, 0), (x, y)]],
        "N": [[(0, y), (0, 0), (x, y), (x, 0)]],
        "O": [ring],
        "R": [[(0, y), (0, 0), (x - c, 0), (x, c), (x, m - c + 0.06 * y), (x - c, m + 0.06 * y), (0, m + 0.06 * y)],
              [(0.45 * x, m + 0.06 * y), (x, y)]],
        "S": [[(x, a), (x, c), (x - c, 0), (c, 0), (0, c), (0, m - c), (c, m)] + bowl + [(0, y - a)]],
        "T": [[(0, 0), (x, 0)], [(half, 0), (half, y)]],
        "U": [[(0, 0), (0, y - c), (c, y), (x - c, y), (x, y - c), (x, 0)]],
        "W": [[(0, 0), (0, y), (0.5 * x, 0.58 * y), (x, y), (x, 0)]],
    }[ch]


def render_drawn(group, chars, height):
    glyphs = []
    for ch in chars:
        width, weight, gap = STROKES["digits" if group == "weekday" and ch.isdigit() else group]
        k, r = 8, weight * 4             # drawn 8 times as large; r: half a stroke there
        w = round(weight * 1.25) if ch == ":" else width
        img = Image.new("L", (w * k, height * k), 0)
        pen = ImageDraw.Draw(img)
        if ch == ":":                    # two square dots, their corners rounded, centred on the digits
            for at in (0.3, 0.7):
                cy = round(height * at - w / 2) * k
                pen.rounded_rectangle((0, cy, w * k - 1, cy + w * k - 1), radius=w * k // 4, fill=255)
        else:
            x, y = (width - weight) * k, (height - weight) * k
            for line in strokes(ch, x, y, min(0.1 * y, 0.25 * x), k):
                pts = [(px + r, py + r) for px, py in line]
                pen.line(pts, fill=255, width=2 * r)
                for px, py in pts:
                    pen.ellipse((px - r, py - r, px + r - 1, py + r - 1), fill=255)
        small = img.reduce(k)
        levels = [min(3, (v + 42) // 85) for v in small.tobytes()]
        rows = b""
        for yy in range(height):
            row = bytearray((w * 2 + 7) // 8)
            for xx in range(w):
                row[xx >> 2] |= levels[yy * w + xx] << (6 - 2 * (xx & 3))
            rows += bytes(row)
        glyphs.append((ch, w, w + gap, gap // 2, rows))
    return height, glyphs


def build(name, paths):
    groups = []
    for group, chars, ref, height, fits in GROUPS:
        src = LABEL_FONT.get(name, name) if group == "label" else name
        if src == DRAWN:
            groups.append(render_drawn(group, chars, height))
            continue
        h, glyphs = render_group(paths[src], FONTS[src][1], chars, ref, height, fits)
        for ch, donor in CHAR_FONT.get(name, {}).items():
            if ch not in chars:
                continue
            dh, dglyphs = render_group(paths[donor], FONTS[donor][1], chars, ref, height, fits)
            glyph = next(gl for gl in dglyphs if gl[0] == ch)
            row = (glyph[1] * 2 + 7) // 8
            bits = glyph[4][(dh - h) * row:] if dh >= h else bytes((h - dh) * row) + glyph[4]
            glyphs = [glyph[:4] + (bits,) if gl[0] == ch else gl for gl in glyphs]
        groups.append((h, glyphs))
    return pack(groups), [(name, h) for (name, *_), (h, _) in zip(GROUPS, groups)]


def build_bezel(paths):
    groups = []
    for _, chars, ref, height, *font in BEZEL_GROUPS:
        name = font[0] if font else BEZEL_FONT
        groups.append(render_group(paths[name], FONTS[name][1], chars, ref, height, [("H", 1000)], below=True))
    return pack(groups), [(name, h) for (name, *_), (h, _) in zip(BEZEL_GROUPS, groups)]


def pack(groups):
    header = bytearray(b"LF\x01" + bytes([len(groups)]))
    pos = len(header) + 4 * len(groups)
    tables, bitmaps = [], bytearray()
    table_pos = []
    for h, glyphs in groups:
        table_pos.append(pos)
        pos += 6 * len(glyphs)
    data_start = pos
    for (h, glyphs), tpos in zip(groups, table_pos):
        header += struct.pack("<BBH", h, len(glyphs), tpos)
        table = bytearray()
        for ch, w, adv, lsb, bits in glyphs:
            table += struct.pack("<BBBbH", ord(ch) if ord(ch) < 256 else 0xB0, w, adv, lsb,
                                 data_start + len(bitmaps))
            bitmaps += bits
        tables.append(table)
    blob = bytes(header) + b"".join(tables) + bytes(bitmaps)
    assert len(blob) < 65536, len(blob)
    return blob


def main():
    out = Path(__file__).resolve().parent.parent / "resources" / "fonts"
    out.mkdir(parents=True, exist_ok=True)
    paths = {}
    for arg in sys.argv[1:]:
        key = Path(arg).name.lower()
        paths[next(n for n, (start, _) in FONTS.items() if key.startswith(start))] = arg
    for name in OUTPUT:
        blob, sizes = build(name, paths)
        (out / f"{name}.bin").write_bytes(blob)
        print(f"{name}.bin: {len(blob)} bytes, heights {sizes}")
    blob, sizes = build_bezel(paths)
    (out / "bezel.bin").write_bytes(blob)
    print(f"bezel.bin: {len(blob)} bytes, heights (with the rows below the baseline) {sizes}")


if __name__ == "__main__":
    main()
