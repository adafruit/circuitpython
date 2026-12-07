# Draws images/icon.png (128x128): a chip with pins and "Lab". Needs Pillow.
# python tools/make-icon.py
import os

from PIL import Image, ImageDraw, ImageFont

S = 4  # drawn at 4x, then scaled down for smooth edges
W = 128 * S
BG = (24, 40, 56)
CHIP = (46, 168, 130)
PIN = (200, 210, 220)
TEXT = (255, 255, 255)


def font(size):
    for name in ("arialbd.ttf", "DejaVuSans-Bold.ttf", "/System/Library/Fonts/Supplemental/Arial Bold.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


img = Image.new("RGBA", (W, W), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
d.rounded_rectangle([0, 0, W - 1, W - 1], radius=22 * S, fill=BG)

x0, y0, x1, y1 = 30 * S, 30 * S, 98 * S, 98 * S
for i in range(5):
    c = x0 + (8 + i * 13) * S
    d.rectangle([c - 3 * S, 16 * S, c + 3 * S, y0], fill=PIN)
    d.rectangle([c - 3 * S, y1, c + 3 * S, 112 * S], fill=PIN)
    d.rectangle([16 * S, c - 3 * S, x0, c + 3 * S], fill=PIN)
    d.rectangle([x1, c - 3 * S, 112 * S, c + 3 * S], fill=PIN)
d.rounded_rectangle([x0, y0, x1, y1], radius=8 * S, fill=CHIP)
d.ellipse([x0 + 7 * S, y0 + 7 * S, x0 + 15 * S, y0 + 15 * S], fill=BG)
d.text(((x0 + x1) // 2, (y0 + y1) // 2 + 3 * S), "Lab", font=font(26 * S), fill=TEXT, anchor="mm")

out = os.path.join(os.path.dirname(__file__), "..", "images", "icon.png")
img.resize((128, 128), Image.LANCZOS).save(out, optimize=True)
print(out)
