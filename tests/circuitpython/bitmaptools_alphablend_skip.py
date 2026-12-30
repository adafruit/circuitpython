# Checks alphablend where skip_source1_index or skip_source2_index leaves only one source.
import bitmaptools
from displayio import Bitmap, Colorspace

RED = 0xF800
GREEN = 0x07E0
BLUE = 0x001F
SKIP = 0x1234


def bitmap(pixels, value_count):
    result = Bitmap(len(pixels), 1, value_count)
    for i, pixel in enumerate(pixels):
        result[i, 0] = pixel
    return result


def blend(source1, source2, colorspace, value_count, *factors, **kwargs):
    dest = bitmap([7] * len(source1), value_count)
    bitmaptools.alphablend(
        dest,
        bitmap(source1, value_count),
        bitmap(source2, value_count),
        colorspace,
        *factors,
        **kwargs,
    )
    return [dest[i, 0] for i in range(len(source1))]


def swap(pixel):
    return (pixel >> 8) | ((pixel & 0xFF) << 8)


print("L8")
row1 = [0, 10, 20, 30, 40, 50]
row2 = [60, 70, 0, 90, 100, 0]
print(blend(row1, row2, Colorspace.L8, 256, 1.0, 0.0, skip_source1_index=0))
print(blend(row1, row2, Colorspace.L8, 256, 0.0, 1.0, skip_source2_index=0))
print(blend(row1, row2, Colorspace.L8, 256, 1.0, 1.0, skip_source1_index=0, skip_source2_index=0))
print(
    blend(
        [0, 10, 0],
        [0, 0, 20],
        Colorspace.L8,
        256,
        1.0,
        1.0,
        skip_source1_index=0,
        skip_source2_index=0,
    )
)
# A mask value of 0 also leaves only source1.
mask = bitmap([255, 0, 255, 255, 0, 255], 256)
print(blend(row1, row2, Colorspace.L8, 256, 0.0, 1.0, mask=mask))

colors = [RED, GREEN, BLUE, 0xFFFF]
skipped = [SKIP] * 4
for name, colorspace, order in (
    ("RGB565", Colorspace.RGB565, lambda pixel: pixel),
    ("RGB565_SWAPPED", Colorspace.RGB565_SWAPPED, swap),
):
    print(name)
    a = [order(pixel) for pixel in colors]
    b = [order(pixel) for pixel in skipped]
    for factor in (1.0, 0.49):
        only1 = blend(a, b, colorspace, 65536, factor, 1.0, skip_source2_index=SKIP)
        only2 = blend(b, a, colorspace, 65536, 1.0, factor, skip_source1_index=SKIP)
        print(factor, ["%04x" % order(pixel) for pixel in only1], only1 == only2)
