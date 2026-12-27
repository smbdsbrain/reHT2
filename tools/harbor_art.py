"""Собственные процедурные материалы Harbor. Вход — имя, формат и размеры слота v3."""
from functools import lru_cache
import hashlib
import math
import random
import re
import struct

import numpy as np
from PIL import Image, ImageColor, ImageDraw

from harbor_ui import CREAM, GOLD, NAVY, RED, SEA, label, screen, sprite

PAINT = ("#d64028", "#ffae25", "#077886", "#f5eace", "#316297", "#982e36", "#567b53")
BLACK = (0, 0, 0, 0)
METAL = "#354951"


def number(value):
    return int.from_bytes(hashlib.blake2s(value.encode(), digest_size=4).digest(), "little")


def grain(seed, color, strength=12, kind=""):
    """Бесшовный шум на нескольких масштабах с независимой зернистостью."""
    rng = np.random.default_rng(seed)
    y, x = np.indices((256, 256), dtype=np.float32) * (math.tau/256)
    noise = rng.normal(0, strength*.45, x.shape)
    for k in (1, 2, 4, 8, 16, 32):
        angle = rng.uniform(0, math.tau)
        noise += strength*.38*np.sin(k*x+np.cos(y*k)+angle)*np.cos(k*y-angle)
    if kind == "road":
        noise += 3*np.sin(47*x)+4*np.cos(4*x)+1.5*np.sin(133*x)
    if kind == "steel":
        noise += 10*np.cos(12*x)+12*np.cos(x)
    if kind == "water":
        noise += 9*np.sin(22*y+3*np.cos(x))+5*np.cos(43*y+np.cos(8*x))
    if kind == "rock":
        noise += 14*np.sin(9*y+np.sin(2*x)+np.sin(y*4+x*2))
    arr = np.clip(np.array(color)+noise[:, :, None], 1, 255).astype(np.uint8)
    return Image.fromarray(arr)


def road(name, seed):
    pic = grain(seed, (80, 90, 93), 10, "road")
    d = ImageDraw.Draw(pic)
    rng = random.Random(seed)
    for _ in range(600):
        a, b = rng.randrange(256), rng.randrange(256)
        d.line((a, b, a+1, b), rng.choice(("#687476", "#39474b")))
    if "zebra" in name:
        for i in range(0, 256, 32):
            d.rectangle((i+4, 12, i+17, 244), "#efe6c7")
    elif name.startswith("road"):
        d.rectangle((126, 16, 129, 134), "#eee6ce")
    return pic


def pine(d, x, y, height, rng):
    width = height*rng.uniform(.16, .26)
    d.rectangle((x-width*.09, y-height*.55, x+width*.09, y), "#503e2f")
    dark, mid, light = rng.choice((("#164439", "#276352", "#629463"),
                                  ("#253e3b", "#376355", "#5a8872"),
                                  ("#244b34", "#437749", "#86a953")))
    for i in range(5, 0, -1):
        a = width*(.36+i*.13)
        b = y-height*(1-i*.11)
        d.polygon([(x, b-.32*height), (x+a, b+.2*height), (x, b+.15*height),
                   (x-a*.9, b+.2*height)], dark)
        d.polygon([(x, b-.32*height), (x+a*.54, b+.1*height), (x-a*.9, b+.2*height)], mid)
        d.polygon([(x, b-.32*height), (x-a*.9, b+.2*height), (x-a*.25, b+.1*height)], light)


def grove(name, seed):
    rng = random.Random(seed)
    pic = Image.new("RGBA", (256, 256), BLACK)
    d = ImageDraw.Draw(pic)
    if name.startswith(("forest", "fon", "mount")):
        d.polygon([(0, 256), (0, 132), (42, 75), (93, 113), (168, 55),
                   (207, 97), (256, 132), (256, 256)], "#507576")
        for x in range(0, 300, 9):
            pine(d, x, 256, rng.randint(55, 169), rng)
    elif re.match(r"tree(?:01|23|45|67|89|\d{4})", name):
        # Paired tree atlases also cover the near, branch-by-branch mesh.
        for x in (65, 191):
            pine(d, x, 255, 254, rng)
            for _ in range(50):
                y = rng.randrange(38, 200)
                radius = rng.randint(7, 17)
                dx = int(y*.3)
                xx = x+rng.randint(-dx, dx)
                d.ellipse((xx-radius, y-radius, xx+radius, y+radius),
                          rng.choice(("#346147", "#24523f", "#477845", "#629344")))
    elif seed % 3:
        pine(d, 128, 255, 255, rng)
    else:
        d.polygon([(110, 255), (124, 52), (144, 255)], "#684832")
        for _ in range(60):
            x, y = rng.randrange(47, 195), rng.randrange(48, 147)
            a = rng.randrange(20, 45)
            d.ellipse((x-a, y-a, x+a, y+a), rng.choice(("#507843", "#274e39", "#668f48", "#8ba952")))
    return pic


def sign(name):
    pic = Image.new("RGBA", (256, 256), BLACK)
    d = ImageDraw.Draw(pic)
    if name.startswith("zspl"):
        d.ellipse((4, 4, 251, 251), CREAM, outline=RED if "end" not in name else METAL, width=19)
        speed = re.search(r"\d+", name)
        if speed:
            label(d, (128, 121), speed[0], 122, 178, NAVY, 3)
        else:
            for i in range(-19, 20, 9):
                d.line((51+i, 210+i, 205+i, 46+i), METAL, 4)
    elif name.startswith(("zturn", "zdetour", "arrow")):
        d.ellipse((3, 3, 252, 252), "#236e9a", outline=CREAM, width=8)
        d.polygon([(24, 107), (137, 107), (137, 55), (224, 128),
                   (137, 201), (137, 151), (24, 151)], CREAM)
        if name.endswith("l"):
            return pic.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
        if name.endswith("_d"):
            return pic.transpose(Image.Transpose.ROTATE_270)
    elif name in ("zgas", "zpark", "zrepair"):
        d.rounded_rectangle((4, 6, 251, 249), 23, "#236e9a", outline=CREAM, width=8)
        label(d, (128, 115), {"zgas": "АЗС", "zpark": "P", "zrepair": "СТО"}[name], 139, 214, CREAM, 3)
    else:
        d.polygon([(128, 4), (254, 234), (2, 234)], RED)
        d.polygon([(128, 41), (223, 215), (33, 215)], CREAM)
        label(d, (128, 144), "+" if "cross" in name else "!", 112, 90, NAVY, 3)
    return pic


def facade(name, seed):
    wall = ("#a95237", "#ae9470", "#c5b798", "#48918b", "#648593")[seed % 5]
    pic = Image.new("RGB", (256, 256), wall)
    d = ImageDraw.Draw(pic)
    if "stoika" in name or "svet" in name or "pole" in name:
        d.rectangle((0, 0, 255, 255), "#597780")
        for y in range(0, 256, 64):
            d.rectangle((0, y, 255, y+2), METAL)
        d.rectangle((0, 184, 255, 220), GOLD)
        d.rectangle((0, 199, 255, 207), METAL)
    elif name.startswith(("airport_butt", "airport_side", "airport_tent", "airport_fuel", "store_b")):
        d.rectangle((0, 0, 255, 255), "#73878a")
        for y in (0, 127, 254):
            d.rectangle((0, y, 255, y+3), METAL)
        for x in (0, 127, 254):
            d.rectangle((x, 0, x+3, 255), METAL)
        d.rectangle((0, 14, 255, 38), GOLD)
    elif "wnd" in name or "window" in name or "winwall" in name:
        d.rectangle((0, 0, 255, 255), "#376071")
        for x in range(0, 256, 64):
            d.polygon([(x, 142), (x+64, 53), (x+64, 94), (x, 183)], "#78a5a9")
            d.line((x, 0, x, 255), METAL, 6)
            d.line((x+4, 0, x+4, 255), "#96adaa", 2)
        for y in (0, 96, 252):
            d.line((0, y, 255, y), NAVY, 8)
    elif "brick" in name or "wall" in name or "tile" in name:
        for y in range(0, 256, 16):
            d.line((0, y, 255, y), "#645952", 2)
            for x in range(y % 32, 256, 32):
                d.line((x, y, x, y+15), "#655953", 2)
                d.line((x, y+2, x+31, y+2), "#cca775")
    elif any(i in name for i in ("roof", "ceil", "shifer", "door", "store_r", "fence", "gate")):
        for x in range(0, 256, 16):
            d.rectangle((x, 0, x+3, 255), METAL)
            d.line((x+4, 0, x+4, 255), "#b3c5b9", 2)
        for y in (16, 238):
            d.line((0, y, 255, y), NAVY, 5)
    elif name.startswith(("town", "store_n", "store_i")) or "name" in name:
        d.rectangle((1, 1, 254, 254), SEA, outline=CREAM, width=10)
        title = "АЭРОПОРТ" if name.startswith(("town_ap", "airport")) else "ПОРТ"
        if name.startswith("store"):
            title = "СКЛАД"
        label(d, (128, 100), title, 66, 205, CREAM, 2)
        label(d, (128, 171), "HARBOR", 43, 160, GOLD, 1)
    else:
        d.rectangle((0, 220, 256, 256), METAL)
        d.rectangle((0, 0, 256, 18), NAVY)
        d.rectangle((0, 18, 256, 23), GOLD)
        for x in range(10, 256, 64):
            for y in (48, 142):
                d.rectangle((x, y, x+43, y+55), NAVY, outline="#eed7ad", width=4)
                d.polygon([(x+5, y+5), (x+38, y+5), (x+6, y+49)], "#70999b")
                d.line((x+22, y, x+22, y+55), CREAM, 2)
                d.line((x, y+26, x+43, y+26), CREAM, 2)
    return pic


def vehicle(name, seed):
    family = name.split("_")[0] + name[-1:].strip("abcdefghijklmnopqrstuvwxyz")
    color = PAINT[number(family) % len(PAINT)]
    if "glass" in name or "mirrorface" in name:
        pic = Image.new("RGBA", (256, 256), (56, 111, 131, 47))
        ImageDraw.Draw(pic).polygon([(0, 0), (245, 0), (10, 100)], (197, 232, 223, 62))
        return pic
    if "wheel" in name or "tire" in name or "_rul" in name:
        pic = Image.new("RGBA", (256, 256), BLACK)
        d = ImageDraw.Draw(pic)
        d.ellipse((1, 1, 254, 254), NAVY, outline="#384650", width=6)
        for i in range(12):
            d.arc((10, 10, 245, 245), i*30, i*30+26, "#405054", 4)
        d.ellipse((53, 53, 202, 202), BLACK if "_rul" in name else "#a5b1aa", outline=METAL, width=7)
        for i in range(8):
            x, y = 128+52*math.sin(math.pi*i/4), 128+52*math.cos(math.pi*i/4)
            d.ellipse((x-9, y-9, x+9, y+9), NAVY)
        d.ellipse((96, 96, 160, 160), METAL, outline=CREAM, width=5)
        return pic
    if any(p in name for p in ("bottom", "chassis", "common_", "parts", "pod", "bak", "tank", "prot")):
        pic = grain(seed, (71, 84, 87), 8, "steel")
        d = ImageDraw.Draw(pic)
        for x in range(0, 256, 64):
            for y in (6, 234):
                d.ellipse((x+9, y, x+17, y+8), METAL, outline="#a2aaa3", width=2)
        return pic
    pic = Image.new("RGB", (256, 256), color)
    d = ImageDraw.Draw(pic)
    d.rectangle((1, 1, 254, 254), outline=METAL, width=3)
    if name.startswith(("contain", "furgon", "strailer", "benzo")):
        for x in range(8, 256, 16):
            d.rectangle((x, 6, x+3, 250), METAL)
        d.rectangle((0, 53, 255, 198), SEA)
        label(d, (128, 116), "HARBOR", 52, 212, CREAM, 1)
        d.rectangle((0, 182, 255, 193), GOLD)
    elif any(i in name for i in ("front", "head", "kabine", "_all")):
        d.polygon([(13, 17), (242, 17), (235, 108), (21, 108)], NAVY)
        d.polygon([(22, 23), (230, 23), (22, 78)], "#6e959f")
        d.rectangle((0, 119, 255, 134), CREAM)
        d.rectangle((48, 157, 208, 226), METAL)
        for y in range(159, 221, 12):
            d.line((51, y, 205, y), NAVY, 7)
        for x in (7, 213):
            d.rectangle((x, 179, x+35, 217), CREAM, outline=NAVY, width=3)
        d.rectangle((0, 231, 256, 244), "#c9c6ac")
    else:
        if "door" in name or "kabside" in name:
            d.polygon([(12, 14), (218, 14), (243, 108), (12, 95)], NAVY)
            d.polygon([(17, 17), (211, 17), (17, 87)], "#86a4a8")
            d.rectangle((14, 108, 63, 119), METAL)
        d.polygon([(0, 133), (255, 133), (255, 155), (0, 176)], CREAM)
        d.rectangle((0, 181, 255, 191), GOLD)
        for x in (97, 121, 145):
            d.polygon([(x, 121), (x+17, 121), (x-8, 179), (x-25, 179)], SEA)
    return pic


def cockpit(name, seed):
    if "glass" in name or "_rul" in name:
        return vehicle(name, seed)
    pic = grain(seed, (47, 60, 67), 7)
    d = ImageDraw.Draw(pic)
    if "pribor" in name or "fuel" in name:
        d.ellipse((2, 2, 254, 254), NAVY, outline="#aeb6aa", width=6)
        for i in range(25):
            d.arc((16, 16, 240, 240), 133+i*11, 135+i*11, CREAM if i < 21 else RED, 17)
        d.line((128, 128, 48, 167), RED, 6)
        d.ellipse((119, 119, 137, 137), GOLD)
    else:
        d.rounded_rectangle((4, 4, 251, 251), 9, outline=NAVY, width=5)
        d.line((7, 11, 245, 11), "#647074", 3)
    return pic


def effect(name, seed):
    y, x = np.indices((256, 256), dtype=np.float32)/128 - 1
    radius = np.hypot(x, y)
    alpha = np.maximum(0, 1-radius)**1.8
    color = (245, 226, 169)
    if "shad" in name or "trace" in name:
        color = (22, 34, 41)
        alpha = np.maximum(0, 1-radius**3)*.74
    elif name.startswith(("smoke", "dust", "vapor", "burn", "m_expl")):
        color = ((255, 105, 27) if name.startswith(("burn", "m_expl")) else
                 (187, 157, 125) if "dust" in name else (189, 199, 193))
        alpha = np.maximum(0, 1-radius**2)*(.72+.18*np.sin(14*x+seed % 47)*np.cos(8*y))
    elif "moon" in name:
        alpha = np.clip((.87-radius)*50, 0, 1)
    elif name.startswith(("drop", "rain")):
        alpha = np.exp(-1000*x*x)*np.maximum(0, 1-y*y)
    elif any(k in name for k in ("stop", "red")):
        color = (255, 59, 33)
    elif any(k in name for k in ("gre", "blue")):
        color = (42, 210, 135) if "gre" in name else (70, 145, 255)
    pic = Image.new("RGB", (256, 256), color)
    pic.putalpha(Image.fromarray((alpha*255).astype(np.uint8)))
    return pic


def water(name, seed):
    pic = grain(seed, (46, 128, 146), 12, "water")
    pic.putalpha(63 if "refl" in name else 227)
    return pic


def sky(name, seed):
    rng = random.Random(seed)
    pic = Image.new("RGBA", (256, 256), BLACK if "_" not in name else "#639bb3")
    d = ImageDraw.Draw(pic)
    for _ in range(10):
        x, y = rng.randrange(256), rng.randrange(256)
        for _ in range(6):
            a, b = x+rng.randrange(-40, 35), y+rng.randrange(-12, 12)
            for i in (-256, 0, 256):
                for j in (-256, 0, 256):
                    d.ellipse((a+i, b+j, a+i+58, b+j+23), (243, 244, 224, 88))
    return pic


def world(family, name, seed):
    if name.startswith(("lg_", "l_noise", "effect_", "m_expl", "smoke", "vapor", "dust", "burn",
                        "trace", "shadtree", "flash", "snow", "drop", "rain", "halo", "lens", "moon",
                        "tlgl", "tlshad")) or "glow" in name:
        return effect(name, seed)
    if family == "cabines":
        return cockpit(name, seed)
    if family == "trucks" or name.startswith(("cys", "furgon", "contain", "benzo", "tank", "tcan")):
        return vehicle(name, seed)
    if name.startswith("sky"):
        return sky(name, seed)
    if name.startswith(("store_sh", "stos_lrepair")):
        return effect("shadow", seed)
    if name.startswith(("sea", "horizon", "refl", "river", "water")):
        return water(name, seed)
    if name.startswith(("tree", "forest", "mount", "fon_", "fon1", "fon2")):
        return grove(name, seed)
    if "road" in name or "asphalt" in name or "zebra" in name:
        return road(name, seed)
    if name.startswith(("z", "arrow_")):
        return sign(name)
    if name.startswith("people"):
        pic = Image.new("RGBA", (256, 256), BLACK)
        d = ImageDraw.Draw(pic)
        d.ellipse((104, 1, 150, 43), "#c99066")
        d.polygon([(76, 46), (176, 46), (163, 145), (88, 145)], PAINT[seed % len(PAINT)])
        d.line((85, 82, 171, 82), GOLD, 12)
        for x in (104, 151):
            d.line((x, 145, x, 252), NAVY, 39)
        return pic
    if name.startswith("tl") and name.endswith(("on", "off")):
        color = RED if "red" in name else GOLD if "yel" in name else "#3ff27b"
        pic = Image.new("RGB", (256, 256), NAVY)
        ImageDraw.Draw(pic).ellipse((10, 10, 245, 245), color if name.endswith("on") else METAL)
        return pic
    if name.startswith(("grass", "field", "leave")):
        return grain(seed, ((113, 142, 72), (134, 154, 87), (94, 126, 67))[seed % 3], 24)
    if name.startswith(("sand", "shore", "dirt", "ground")):
        return grain(seed, (187, 154, 107), 18)
    if name.startswith(("stone", "concrete", "rock", "tun", "ovrag")):
        return grain(seed, (127, 124, 109), 27, "rock")
    if name.startswith(("stolb", "bridge", "br", "post", "back", "metal", "fonar")):
        return grain(seed, (116, 132, 132), 10, "steel")
    return facade(name, seed)


def packed(pic, fmt, key=0):
    r, g, b, a = np.asarray(pic.convert("RGBA"), dtype=np.uint16).transpose(2, 0, 1)
    if fmt == "rgb565":
        data = (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)
    elif fmt == "rgb555":
        data = (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3)
    elif fmt == "argb4444":
        data = (a >> 4) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | (b >> 4)
    else:
        raise ValueError(f"Формат {fmt}")
    if fmt != "argb4444" and pic.mode == "RGBA":
        data[a < 128] = key  # color key
    return data.astype("<u2").tobytes()


def menu_palette():
    colors = [(r, g, b) for r in range(0, 256, 51) for g in range(0, 256, 51) for b in range(0, 256, 51)]
    colors += [ImageColor.getrgb(c) for c in (
        NAVY, SEA, CREAM, GOLD, RED, METAL, "#ffde8a", "#f7b578", "#a07166", "#545f69", "#345465",
        "#257081", "#fbc57c", "#e69257", "#78aaa8", "#184c65", "#388397", "#1b3946", "#163947",
        "#135c68", "#0b4958", "#378188", "#173944", "#80aaa8", "#769ea1", "#e8dcb9")]
    while len(colors) < 256:
        colors.append((255, 255, 255) if len(colors) == 255 else (26, 59, 83+(len(colors)-242)*4))
    colors[:5] = [(n, n, n) for n in (0, 64, 128, 192, 255)]
    return bytes(c for color in colors for c in color)


def indexed_pixels(pic, palette):
    if not palette or len(palette) != 768:
        raise ValueError("Отсутствует общая палитра меню")
    lut = Image.new("P", (1, 1))
    lut.putpalette(palette)
    return pic.convert("RGB").quantize(palette=lut, dither=Image.Dither.NONE).tobytes()


def sprite_spans(ident, fmt, w, h, palette):
    name = ident.replace("\\", "/").split("/")[-1].lower().rsplit(".", 1)[0]
    pic = sprite(name, w, h, number(name))
    indexed = fmt == "index8"
    pixels = indexed_pixels(pic, palette) if indexed else packed(pic, fmt)
    stride = 1 if indexed else 2
    visible = np.asarray(pic.getchannel("A")) >= 128
    output = bytearray()
    for y, row in enumerate(visible):
        edges = np.flatnonzero(np.diff(row, prepend=False, append=False))
        for left, right in edges.reshape((-1, 2)):
            for x in range(left, right, 127):
                count = min(int(right)-x, 127)
                output.extend(struct.pack("<HHH", y, x, count))
                start = (y*w+x)*stride
                output.extend(pixels[start:start+count*stride])
    return output


def paint(role, ident, fmt, width, height, mips, palette, key):
    group = role.removeprefix("libraries/").split("/")
    family = re.sub(r"\d+$", "", group[-1]) if group[0] == "common" else "load" if group == ["load"] else "env"
    name = ident.replace("\\", "/").split("/")[-1].lower().rsplit(".", 1)[0]
    return texture(family, name, fmt, width, height, mips, palette, key)


@lru_cache(maxsize=384)
def texture(family, name, fmt, w, h, mips, palette, key):
    seed = number(family + "/" + name)
    if fmt == "rg8":
        y, x = np.indices((h, w), dtype=np.float32)
        a = math.tau*(x/w+3*y/h)
        b = math.tau*(2*x/w-5*y/h)
        data = np.stack((15*np.sin(a)+6*np.cos(b), 23*np.sin(b)-4*np.cos(a)), axis=2)
        return {"pixels": data.astype(np.int8).tobytes()}
    if family in ("load", "esc", "ind"):
        pic = screen(name, w, h, seed)
    else:
        pic = world(family, name, seed).resize((w, h), Image.Resampling.LANCZOS)
    if fmt == "index8":
        # The menu mixes textured backgrounds with indexed sprites sharing this palette.
        return {"rgb": palette, "pixels": indexed_pixels(pic, palette)}
    buffers = {"pixels": packed(pic, fmt, key)}
    if mips:
        levels = bytearray()
        while pic.width > 1:
            pic = pic.resize((pic.width//2, pic.height//2), Image.Resampling.BOX)
            levels.extend(packed(pic, fmt, key))
        buffers["mips"] = bytes(levels)
    return buffers
