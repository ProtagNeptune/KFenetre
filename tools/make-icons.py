# SPDX-License-Identifier: GPL-2.0-or-later
"""Draws the KFenetre icons (the same shapes as assets/*.svg) and writes the .ico files.

Needs Pillow (run with pythonw/python):  python tools/make-icons.py [--preview DIR]
Writes: assets/kfenetre.ico, kfenetre-options.ico, kfenetre-restore.ico
        src/options/icons/kfenetre-options-{16,32,64,256}.png  (window icon of kfenetre-options)
Each .ico holds 16, 20, 24, 32, 48, 64 (BMP) and 256 (PNG). If you change a shape, change the SVG too.
"""
import io
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
SIZES = (16, 20, 24, 32, 48, 64, 256)
PNG_SIZES = (16, 32, 64, 256)

FRAME, PAPER, PANE = "#2b7fe0", "#eef5ff", "#8fc0f4"
NAVY, BADGE, PANEL = "#12304f", "#f5faff", "#1d4f86"


def build(variant, size):
    """Draw at 64 units, 'ss' times larger, then shrink: anti-aliasing."""
    ss = 16 if size <= 64 else 8
    n = size * ss
    k = n / 64.0
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    def box(x0, y0, x1, y1):
        return [x0 * k, y0 * k, x1 * k - 1, y1 * k - 1]

    def rr(x0, y0, x1, y1, r, fill, target=d):
        target.rounded_rectangle(box(x0, y0, x1, y1), radius=r * k, fill=fill)

    def disc(cx, cy, r, fill, target=d):
        target.ellipse([(cx - r) * k, (cy - r) * k, (cx + r) * k - 1, (cy + r) * k - 1], fill=fill)

    def line(points, w, fill):
        pts = [(x * k, y * k) for x, y in points]
        d.line(pts, fill=fill, width=round(w * k), joint="curve")
        for x, y in (points[0], points[-1]) if len(points) < 3 else points:
            disc(x, y, w / 2.0, fill)

    rr(4, 6, 60, 58, 7, FRAME)
    rr(9, 15, 55, 43, 2, PAPER)
    rr(14, 20, 35, 36, 1.5, PANE)
    # the panel: the bottom of the window, cut to its rounded corners
    panel = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    ImageDraw.Draw(panel).rectangle(box(4, 46, 60, 58), fill=PANEL)
    mask = Image.new("L", (n, n), 0)
    rr(4, 6, 60, 58, 7, 255, ImageDraw.Draw(mask))
    clipped = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    clipped.paste(panel, (0, 0), mask)
    img.alpha_composite(clipped)
    d = ImageDraw.Draw(img)
    rr(9, 49, 15, 55, 1.5, PANE)
    rr(19, 50.5, 22, 53.5, 1, PAPER)
    rr(25, 50.5, 28, 53.5, 1, PAPER)

    if variant != "main":
        if size <= 24:
            # small sizes: a bigger badge and heavier strokes, so the mark stays readable (not in the SVGs)
            cx, cy, r1, r2, lw = 44, 42, 16, 12.5, 5
        else:
            cx, cy, r1, r2, lw = 46, 44, 14, 11.5, None
        disc(cx, cy, r1, NAVY)
        disc(cx, cy, r2, BADGE)
        if variant == "options":
            w = lw or 2.6
            dy, hx = (6.5, 7) if lw else (5, 7)
            kx = (cx + 3.5, cx - 3.5)
            line([(cx - hx, cy - dy), (cx + hx, cy - dy)], w, NAVY)
            line([(cx - hx, cy + dy), (cx + hx, cy + dy)], w, NAVY)
            kr = 4.2 if lw else 3.2
            for kcx, kcy in ((kx[0], cy - dy), (kx[1], cy + dy)):
                disc(kcx, kcy, kr + (0.8 if not lw else 0.6), NAVY)
                disc(kcx, kcy, kr - (0.8 if not lw else 0.6), FRAME)
        else:
            w = 3.6 if lw else 3.2
            s = 7.5 if lw else 6
            line([(cx + 1, cy - s), (cx - s + 1, cy), (cx + 1, cy + s)], w, NAVY)
            line([(cx - s + 1, cy), (cx + s, cy)], w, NAVY)
    return img.resize((size, size), Image.LANCZOS)


def png_bytes(img):
    b = io.BytesIO()
    img.save(b, "PNG", optimize=True)
    return b.getvalue()


def dib_bytes(img):
    """Image data of an ICO entry: 32 bit BGRA, bottom-up, plus an empty AND mask."""
    w, h = img.size
    px = img.load()
    rows = []
    for y in range(h - 1, -1, -1):
        rows.append(b"".join(struct.pack("<BBBB", px[x, y][2], px[x, y][1], px[x, y][0], px[x, y][3]) for x in range(w)))
    mask_row = b"\x00" * (((w + 31) // 32) * 4)
    header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    return header + b"".join(rows) + mask_row * h


def write_ico(path, variant):
    entries = []
    for s in SIZES:
        img = build(variant, s)
        entries.append((s, png_bytes(img) if s >= 256 else dib_bytes(img)))
    out = struct.pack("<HHH", 0, 1, len(entries))
    offset = 6 + 16 * len(entries)
    for s, data in entries:
        out += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    path.write_bytes(out + b"".join(data for _, data in entries))


def main():
    preview = None
    if "--preview" in sys.argv:
        preview = Path(sys.argv[sys.argv.index("--preview") + 1])
    names = {"main": "kfenetre", "options": "kfenetre-options", "restore": "kfenetre-restore"}
    (ROOT / "assets").mkdir(exist_ok=True)
    for v, name in names.items():
        write_ico(ROOT / "assets" / (name + ".ico"), v)
    icons = ROOT / "src" / "options" / "icons"
    icons.mkdir(parents=True, exist_ok=True)
    for s in PNG_SIZES:
        (icons / ("kfenetre-options-%d.png" % s)).write_bytes(png_bytes(build("options", s)))
    if preview:
        preview.mkdir(parents=True, exist_ok=True)
        for bg_name, bg in (("light", (255, 255, 255, 255)), ("dark", (32, 33, 36, 255))):
            sheet = Image.new("RGBA", (3 * 300, 3 * 300 // 1), bg)
            sheet = Image.new("RGBA", (900, 560), bg)
            for i, v in enumerate(names):
                x = i * 300
                sheet.alpha_composite(build(v, 256), (x + 22, 10))
                sheet.alpha_composite(build(v, 32), (x + 40, 290))
                sheet.alpha_composite(build(v, 16), (x + 120, 290))
                # 16 px and 32 px shown 8x and 4x larger (nearest) to judge the pixels
                sheet.alpha_composite(build(v, 16).resize((128, 128), Image.NEAREST), (x + 20, 340))
                sheet.alpha_composite(build(v, 32).resize((128, 128), Image.NEAREST), (x + 160, 340))
                sheet.alpha_composite(build(v, 24), (x + 200, 290))
                sheet.alpha_composite(build(v, 48), (x + 240, 280))
            sheet.save(preview / ("preview-%s.png" % bg_name))
    print("done")


if __name__ == "__main__":
    main()
