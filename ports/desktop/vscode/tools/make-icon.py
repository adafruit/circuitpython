# Draws images/icon.png (128x128): the MakerClass pixel-art logo and "LAB" in its style, each
# pixel 2x2. Needs Pillow. python tools/make-icon.py
# The logo is MakerClassCZ's GitHub avatar (460x460, a 50x50 grid): tools/makerclass-logo.png.
import os

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
G = 64  # the icon's grid, 2x2 screen pixels each
DARK = (64, 64, 64, 255)  # the logo's outline
FILL = (140, 187, 62, 255)  # the logo's battery green
WHITE = (255, 255, 255, 255)
FONT = {
    "L": ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
}


def logo_grid():
    """The logo's 50x50 pixels (None where transparent), cropped to what it draws."""
    src = Image.open(os.path.join(HERE, "makerclass-logo.png")).convert("RGBA")
    n = 50
    s = src.size[0] / n
    p = src.load()
    grid = [[p[int((x + 0.5) * s), int((y + 0.5) * s)] for x in range(n)] for y in range(n)]
    grid = [[c if c[3] >= 128 else None for c in row] for row in grid]
    xs = [x for y in range(n) for x in range(n) if grid[y][x]]
    ys = [y for y in range(n) for x in range(n) if grid[y][x]]
    return [row[min(xs) : max(xs) + 1] for row in grid[min(ys) : max(ys) + 1]]


def main():
    logo = logo_grid()
    lw, lh = len(logo[0]), len(logo)
    canvas = [[None] * G for _ in range(G)]
    top, lx = 1, (G - lw) // 2
    for y in range(lh):
        for x in range(lw):
            if logo[y][x]:
                canvas[top + y][lx + x] = logo[y][x]
    # "LAB": the 5x7 letters at 2x, a dark outline one pixel around
    scale, gap = 2, 3
    tw = 3 * 5 * scale + 2 * gap
    tx, ty = (G - tw) // 2, top + lh + 2
    mask = set()
    for i, ch in enumerate("LAB"):
        for r, line in enumerate(FONT[ch]):
            for c, bit in enumerate(line):
                if bit == "1":
                    for dy in range(scale):
                        for dx in range(scale):
                            mask.add(
                                (tx + i * (5 * scale + gap) + c * scale + dx, ty + r * scale + dy)
                            )
    for x, y in mask:
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                if (x + dx, y + dy) not in mask:
                    canvas[y + dy][x + dx] = DARK
    for x, y in mask:
        canvas[y][x] = FILL
    img = Image.new("RGBA", (2 * G, 2 * G), (0, 0, 0, 0))
    q = img.load()
    r = 6  # the white tile's corners, in grid pixels
    for y in range(G):
        for x in range(G):
            cx, cy = min(x, G - 1 - x), min(y, G - 1 - y)
            inside = not (cx < r and cy < r and (r - cx) ** 2 + (r - cy) ** 2 > r * r)
            col = canvas[y][x] or (WHITE if inside else None)
            if col:
                for dy in range(2):
                    for dx in range(2):
                        q[2 * x + dx, 2 * y + dy] = col
    img.save(os.path.join(HERE, "..", "images", "icon.png"))


main()
