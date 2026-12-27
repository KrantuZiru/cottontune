# Draws src/app/icon.ico: a grey bunny with orange headphones. Needs Pillow.
import os, sys
from PIL import Image, ImageDraw

DARK, TILE, EDGE = (38, 38, 38), (62, 62, 62), (120, 120, 120)
FUR, SHADE, LINE = (205, 205, 205), (160, 160, 160), (28, 28, 28)
ORANGE, DEEP = (255, 154, 26), (196, 84, 0)

def bunny(size):
    k = 1024 / 256                                            # drawn large on a 256 grid, then made smaller
    im = Image.new("RGBA", (1024, 1024), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    small = size <= 32                                        # no room for details
    pen = 9 if small else 5
    def box(x0, y0, x1, y1): return [x0 * k, y0 * k, x1 * k, y1 * k]
    def blob(b, fill, grow=0): d.ellipse(box(b[0] - grow, b[1] - grow, b[2] + grow, b[3] + grow), fill=fill)
    if not small:
        d.rounded_rectangle(box(4, 4, 252, 252), 44 * k, fill=EDGE)
        d.rounded_rectangle(box(9, 9, 252, 252), 40 * k, fill=DARK)
        d.rounded_rectangle(box(9, 9, 247, 247), 38 * k, fill=TILE)

    def ear(cx, cy, w, h, turn):
        layer = Image.new("RGBA", im.size, (0, 0, 0, 0))
        e = ImageDraw.Draw(layer)
        e.ellipse(box(cx - w - pen, cy - h - pen, cx + w + pen, cy + h + pen), fill=LINE)
        e.ellipse(box(cx - w, cy - h, cx + w, cy + h), fill=FUR)
        e.ellipse(box(cx - w * .48, cy - h * .72, cx + w * .48, cy + h * .8), fill=ORANGE)
        im.alpha_composite(layer.rotate(turn, center=(cx * k, (cy + h) * k), resample=Image.BICUBIC))
    if small: ear(92, 66, 23, 58, 10); ear(164, 66, 23, 58, -10)
    else: ear(98, 74, 18, 50, 10); ear(158, 74, 18, 50, -10)

    head = (48, 100, 208, 246) if small else (62, 108, 194, 226)
    blob(head, LINE, pen)
    blob(head, FUR)
    x0, y0, x1, y1 = head
    band = 20 if small else 13
    arc = (x0 - 12, y0 - 10, x1 + 12, y1 + 30)                # the headband, over the head and in front of the ears
    d.arc(box(arc[0] - 4, arc[1] - 4, arc[2] + 4, arc[3] + 4), 188, 352, fill=LINE, width=int((band + 8) * k))
    d.arc(box(*arc), 188, 352, fill=ORANGE, width=int(band * k))
    my = (y0 + y1) / 2 + 6
    cw, ch = (24, 40) if small else (17, 31)
    for cx, side in ((x0 - 4, -1), (x1 + 4, 1)):
        d.rounded_rectangle(box(cx - cw - 4, my - ch - 4, cx + cw + 4, my + ch + 4), 15 * k, fill=LINE)
        d.rounded_rectangle(box(cx - cw, my - ch, cx + cw, my + ch), 12 * k, fill=ORANGE)
        if not small: d.rounded_rectangle(box(cx - side * 5 - 4, my - ch, cx - side * 5 + 5, my + ch), 4 * k, fill=DEEP)
    ew, eh, off = (13, 17, 34) if small else (8.5, 12, 28)
    for cx in (128 - off, 128 + off):
        blob((cx - ew, my - 14 - eh, cx + ew, my - 14 + eh), LINE)
        if not small: blob((cx - 1, my - 23, cx + 6, my - 16), (255, 255, 255))
    ny = my + 14
    d.polygon([(118 * k, ny * k), (138 * k, ny * k), (128 * k, (ny + 10) * k)], fill=DEEP if small else ORANGE)
    if not small:
        for a, b in ((112, 128), (128, 144)): d.arc(box(a, ny + 4, b, ny + 20), 10, 170, fill=LINE, width=int(3.5 * k))
    return im.resize((size, size), Image.LANCZOS)

sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
pictures = [bunny(s) for s in sizes]
out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "src", "app", "icon.ico")
pictures[-1].save(out, sizes=[(s, s) for s in sizes], append_images=pictures[:-1])
if len(sys.argv) > 2:                                         # a sheet to look at
    sheet = Image.new("RGB", (900, 300), (30, 30, 34)); sheet.paste((235, 235, 235), (0, 270, 900, 300)); x = 10
    for p in reversed(pictures): sheet.paste(p, (x, 10), p); x += p.width + 14
    small = pictures[0].resize((128, 128), Image.NEAREST); sheet.paste(small, (590, 130), small)
    small = pictures[3].resize((128, 128), Image.NEAREST); sheet.paste(small, (740, 130), small)
    sheet.save(sys.argv[2])
