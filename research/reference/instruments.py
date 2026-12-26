"""Read seven-segment instruments on the 800x600 original HUD, no game assets."""
# Top, upper right, lower right, bottom, lower left, upper left, middle.
MASKS = {126: 0, 48: 1, 109: 2, 121: 3, 51: 4, 91: 5, 95: 6, 112: 7, 127: 8, 123: 9}
LARGE = [(349, 13), (354, 17), (351, 30), (346, 35),
         (341, 30), (344, 17), (348, 24)]
SMALL = [(450, 22), (453, 26), (452, 33), (448, 37),
         (446, 33), (447, 26), (449, 29)]
# Number of dark pixels on selected rows, for the four states used by this test.
GEARS = {(3, 4, 7, 4, 3): "N", (2, 3, 2, 2, 2): "1",
         (4, 4, 2, 2, 6): "2", (6, 2, 2, 4, 4): "3"}


def digits(dark, positions, offsets):
    number = None
    for offset in offsets:
        bits = 0
        for x, y in positions:
            bits = bits * 2 + int(dark(x+offset, y))
        if not bits and number is None:
            continue
        if bits not in MASKS:
            return None
        number = (number or 0) * 10 + MASKS[bits]
    return number


def read_hud(pixel):
    def dark(x, y):
        return max(pixel[x, y][:3]) < 40

    if dark(400, 18):
        return dict(kmh=None, rpm100=None, gear=None, remaining=None)
    for left in (508, 485):
        signature = tuple(sum(dark(x, y) for x in range(left, left+9))
                          for y in (11, 12, 15, 18, 19))
        if signature in GEARS:
            break
    speed = digits(dark, LARGE, (-34, -17, 0))
    rpm = digits(dark, SMALL, (-12, 0))
    minutes = digits(dark, SMALL, (-289, -277))
    seconds = digits(dark, SMALL, (-255, -243))
    remaining = None
    if minutes is not None and seconds is not None and seconds < 60:
        remaining = minutes*60 + seconds
    return dict(kmh=speed, rpm100=rpm, gear=GEARS.get(signature), remaining=remaining)


def panel(pixel):
    r, g, b = pixel[108, 296][:3]
    x, y, z = pixel[125, 295][:3]
    return r > 200 and g < 45 and b < 45 and min(x, y) > 200 and z < 45
