#!/usr/bin/env python3
"""Builds the PS Vita's icon and LiveArea pictures (sce_sys/) from the HOME Menu art's full-size sources.

  python platform/vita/make-livearea.py

bg0.png (840x500) and startup.png (280x158, the gate): the banner with Samus and the baby Metroid, its
"3DS PORT" plate saying "PS VITA PORT". icon0.png (128x128): the baby Metroid. The system only loads
8-bit palette PNGs: all three are saved that way. Needs Pillow, and a Windows font for the plate.
"""
import glob
import os

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ART = os.path.normpath(os.path.join(HERE, "..", "..", "resources", "variants", "highres"))
OUT = os.path.join(HERE, "sce_sys")


def art(pattern):
    found = glob.glob(os.path.join(ART, pattern))
    if not found:
        raise SystemExit(f"no {pattern} in {ART}")
    return Image.open(found[0]).convert("RGBA")


def banner():
    img = art("banner*metroid*").convert("RGB")
    img = img.resize((1376, 768), Image.LANCZOS)
    d = ImageDraw.Draw(img)
    for x in range(262, 545):  # the plate's text, covered by the plate's own colours above and below it
        a, b = img.getpixel((x, 394)), img.getpixel((x, 428))
        for y in range(395, 428):
            t = (y - 394) / 34
            d.point((x, y), tuple(round(p + (q - p) * t) for p, q in zip(a, b)))
    font = ImageFont.truetype("bahnschrift.ttf", 32)
    font.set_variation_by_name("Bold")
    d.text((403, 411), "PS VITA PORT", font=font, fill=(112, 200, 232), anchor="mm")
    return img


def save8(img, name, size):
    path = os.path.join(OUT, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    img.resize(size, Image.LANCZOS).convert("RGB").quantize(colors=256, method=Image.Quantize.MEDIANCUT).save(path, optimize=True)
    print(name, Image.open(path).size)


if __name__ == "__main__":
    b = banner()
    save8(b.crop((43, 0, 1333, 768)), "livearea/contents/bg0.png", (840, 500))
    save8(b.crop((8, 0, 1369, 768)), "livearea/contents/startup.png", (280, 158))
    icon = art("icon*metroid*")
    back = Image.new("RGBA", icon.size, (6, 12, 24, 255))
    save8(Image.alpha_composite(back, icon), "icon0.png", (128, 128))
