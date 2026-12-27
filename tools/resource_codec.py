"""Преобразование ресурсов установки в независимые записи и буферы reHT2."""
import json
import math
import struct
from pathlib import Path


def require(ok, message):
    if not ok:
        raise ValueError(message)


def encode(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":"), sort_keys=True, allow_nan=False).encode()


class Bundle:
    """Offsets in the JSON index are relative to the first byte following the index."""
    def __init__(self, schema):
        self.index = {"schema": schema}
        self.data = bytearray()

    def add(self, data):
        self.data.extend(b"\0" * (-len(self.data) % 4))
        pos = len(self.data)
        self.data.extend(data)
        return [pos, len(data)]

    def pack(self):
        index = encode(self.index)
        index += b" " * (-len(index) % 4)
        return struct.pack("<4sI", b"RHP3", len(index)) + index + self.data


def chunks(data, pos, end):
    while pos < end:
        key, size = struct.unpack_from("<4sI", data, pos)
        pos += 8
        require(pos + size <= end, "Повреждён блок графики")
        yield key, data[pos:pos+size]
        pos += (size+3) & ~3


PIXEL_FORMAT = {(63488, 2016, 31, 0): "rgb565", (31744, 992, 31, 0): "rgb555",
                (3840, 240, 15, 61440): "argb4444", (0, 0, 0, 0): "rg8"}


def image(bundle, data):
    extra, pal, typ, _, n, bits, _, _, w, h, depth, desc = struct.unpack_from("<BBBHHBHHHHBB", data)
    require(0 < w <= 8192 and 0 < h <= 8192 and w*h <= 16777216, "Размер текстуры")
    result = dict(width=w, height=h)
    start = 18 + extra
    if typ == 1 and pal == 1 and depth == 8 and n == 256 and bits == 24:
        # Keep indices. The active palette can change while the menu is visible.
        colors = data[start:start+768]
        require(len(colors) == 768, "Неполная палитра")
        result["rgb"] = bundle.add(b"".join(bytes((r,g,b)) for b,g,r in struct.iter_unpack("BBB", colors)))
        start += 768
        pixels = data[start:start+w*h]
        result["format"] = "index8"
    else:
        require(typ == 2 and pal == 0 and depth == 16 and data[18:22] == b"LOFF", "Неизвестный тип текстуры")
        end, = struct.unpack_from("<I", data, 26)
        pixels = data[start:end]
        for tag, body in chunks(data, end, len(data)):
            if tag == b"PFRM":
                result["format"] = PIXEL_FORMAT[struct.unpack_from("<IIII", body)]
            elif tag == b"LVMP":
                require(len(body) >= 16 and len(body)-16 <= w*h, "Длина уровней текстуры")
                result["mips"] = bundle.add(body[16:])
            elif tag == b"ENDR":
                break
            else:
                raise ValueError("Неизвестное расширение текстуры")
    pitch = w if result.get("format") == "index8" else w*2
    require("format" in result and len(pixels) == pitch*h, "Неполная текстура")
    if not desc & 32:
        pixels = b"".join(pixels[i:i+pitch] for i in range(pitch*(h-1), -1, -pitch))
    result["pixels"] = bundle.add(pixels)
    return result


def mask(bundle, data):
    w, h = struct.unpack_from("<HH", data, 4)
    require(0 < w <= 8192 and 0 < h <= 8192 and w*h <= 16777216, "Размер маски")
    bpp = {b"MASK": 1, b"MS16": 2}[data[:4]]
    # Sparse scanlines. Transparent spans have no entry. Colour zero may be opaque.
    pos, spans = 776, bytearray()
    for y in range(h):
        x = 0
        while x < w:
            require(pos < len(data), "Обрыв маски")
            run = data[pos]
            pos += 1
            count = run & 127
            require(count and x+count <= w, "Длина строки маски")
            if not run & 128:
                spans.extend(struct.pack("<HHH", y, x, count))
                spans.extend(data[pos:pos+count*bpp])
                pos += count*bpp
                require(pos <= len(data), "Обрыв пикселей маски")
            x += count
    return dict(width=w, height=h, format="index8" if bpp == 1 else "rgb555", spans=bundle.add(spans))


def material(tokens):
    props = {"id": tokens[0]}
    args = iter(" ".join(tokens[1:]).replace('"', " ").split())
    for key in args:
        if key in ("tex", "ttx", "itx"):
            props["image"] = int(next(args)) - 1
            props["sampling"] = {"tex": "color", "ttx": "transparent", "itx": "opaque"}[key]
        elif key in ("col", "msk", "par", "att", "coord"):
            field = dict(col="color", msk="mask", par="parent", att="attribute", coord="uv")[key]
            props[field] = int(next(args))-1
        elif key in ("specular", "power", "reflect", "transp", "rot"):
            val = float(next(args))
            if key == "rot":
                props["rotation"] = math.radians(val)
            else:
                props[{"transp":"transparency","reflect":"reflection"}.get(key,key)] = val
        elif key.startswith("env"):
            props["environment"] = [int(key[3:] or 0), float(next(args,1)), float(next(args,1))]
        elif key in ("move", "RotPoint"):
            props["motion" if key=="move" else "pivot"] = [float(next(args)), float(next(args))]
        elif key in ("alphamirr","wave","bumpcoord","usecol","noz","nof","notile","notileu","notilev"):
            props[key] = True
        else:
            raise ValueError("Неизвестное свойство материала " + key)
    return props


def library(data):
    doc = Bundle("reht2.library/1")
    pos = 0

    def line():
        nonlocal pos
        end = data.index(b"\0", pos)
        tokens = data[pos:end].decode("cp1251").split()
        pos = end+1
        return tokens

    keys = {"TEXTUREFILES":"images", "MASKFILES":"masks", "PALETTEFILES":"palettes",
            "SOUNDFILES":"clips", "SOUNDS":"sounds", "MATERIALS":"materials", "COLORS":"colors"}
    doc.index["groups"] = []
    while pos < len(data):
        section = line()
        if not section:
            continue
        doc.index["groups"].append(keys.get(section[0],section[0].lower()))
        if len(section)==2 and section[1]=="0":
            continue
        kind = keys[section[0]]
        dest = doc.index.setdefault(kind, [])
        count = int(section[1])
        require(0 <= count <= 65536, "Размер библиотеки")
        for _ in range(count):
            entry = line()
            while not entry:
                entry = line()
            if kind == "colors":
                dest.append([float(c) for c in entry])
            elif kind == "materials":
                dest.append(material(entry))
            elif kind == "sounds":
                dest.append(dict(id=entry[0], clip=int(entry[1])-1))
            else:
                size, = struct.unpack_from("<I", data, pos)
                pos += 4
                body = data[pos:pos+size]
                pos += size
                require(len(body) == size, "Повреждён объект библиотеки")
                obj = dict(id=entry[0])
                if kind == "images":
                    obj.update(image(doc, body))
                    obj["usage"] = "lazy" if "noload" in entry else "static" if "memfix" in entry else "stream"
                elif kind == "masks":
                    obj.update(mask(doc, body))
                    if "noload" in entry:
                        obj["usage"] = "layer"
                elif kind == "clips":
                    require(body[:4] == b"RIFF" and body[8:12] == b"WAVE", "Формат звука")
                    obj["wav"] = doc.add(body)
                elif kind == "palettes":
                    rgb = next(v for k,v in chunks(body,8,len(body)) if k==b"PALT")
                    require(len(rgb)==768, "Длина палитры")
                    obj["rgb"] = doc.add(rgb)
                dest.append(obj)
    return doc.pack()


def heightfield(data):
    from array import array
    import sys

    def f32(v):
        return struct.unpack("<f", struct.pack("<f", v))[0]

    require(len(data) == 257*257*2, "Размер участка ландшафта")
    scale, zero = f32(0.000015259022), f32(474.9)
    values = array("f", ((u*scale-0.5)*100+zero for u, in struct.iter_unpack("<H", data)))
    if sys.byteorder != "little":
        values.byteswap()
    result = Bundle("reht2.heightfield/1")
    result.index.update(width=257, height=257, metres=result.add(values.tobytes()))
    return result.pack()


def font(data, bitmap):
    result = Bundle("reht2.font/1")
    if bitmap:
        count, start, _, w, h = struct.unpack_from("5B", data, 16)
        advances = list(data[250:250+count])
        offsets = [0]*count
        size = count*h*((w+7)//8)
        bits = data[344:344+size]
        require(count and w and h and len(bits) == size, "Неполный шрифт")
        first, variable = start+32, bool(advances[0])
    else:
        atlas = image(result, data)
        atlas["id"] = "atlas"
        result.index["atlas"] = atlas
        stride = atlas["width"]
        w, h = stride//16, atlas["height"]//16-1
        require(stride == w*16 and atlas["height"] == 16*(h+1) and 0 < w < 255 and h > 0,
                "Размер атласа глифов")
        pos, size = atlas["pixels"]
        fmt = "B" if atlas["format"] == "index8" else "<H"
        pixels = [v != 0 for v, in struct.iter_unpack(fmt, result.data[pos:pos+size])]
        bits, advances, offsets = bytearray(), [], []
        for i in range(256):
            base = stride*(h+1)*(i//16) + w*(i % 16)
            row = pixels[base:base+w]
            left = row.index(True) if True in row else w
            right = row.index(False, left) if False in row[left:] else w
            offsets.append(left)
            advances.append(right+1 if right else 0)
            for _ in range(h):
                base += stride
                for x in range(0, w, 8):
                    bits.append(sum((128 >> j) for j in range(min(8,w-x)) if pixels[base+x+j]))
        first, variable = 0, True
    result.index.update(width=w, height=h, first=first, variable=variable, advances=advances,
                        bearings=offsets, coverage=result.add(bits))
    return result.pack()


def overlay(data):
    layers = []
    kinds = {".txr": "image", ".tga": "image", ".msk": "mask", ".wav": "audio", ".plm": "palette"}
    current = None
    for line in data.decode("cp1251").splitlines():
        terms = line.split()
        if not terms:
            continue
        token = terms[0]
        if current is None:
            require(token in ("CLUSTER", "OVERLAY", "ROOM"), "Тип слоя " + token)
            current = dict(kind=token.lower(), id=terms[1] if len(terms) > 1 else "", items=[])
            layers.append(current)
        elif token == "END":
            current = None
        else:
            current["items"].append(dict(kind=kinds.get(Path(token).suffix.lower(), "child"), id=token))
    return dict(schema="reht2.layers/1", layers=layers)


def locale(data):
    import re
    strings = []
    for line in data.splitlines():
        _, quote, text = line.partition(b'"')
        if quote:
            text = re.sub(rb"\\([0-7]{3})", lambda m: bytes([int(m[1], 8)]), text.split(b'"', 1)[0])
            strings.append(text.decode("cp1251"))
    require(0 < len(strings) <= 1000, "Количество локализованных строк")
    return dict(schema="reht2.strings/1", strings=strings)


def settings(data):
    sections = []
    for line in data.decode("cp1251").splitlines():
        line = line.strip()
        if not line or line.startswith((";", "#")):
            continue
        if line.startswith("[") and "]" in line:
            sections.append(dict(id=line[1:line.index("]")].strip(), entries=[]))
        else:
            key, eq, value = line.partition("=")
            require(sections and eq and key.strip(), "Некорректный параметр настроек")
            key = key.strip()
            if sections[-1]["id"].lower() == "install" and key.lower() in (
                    "home", "base", "movie", "music", "source", "setup"):
                continue
            sections[-1]["entries"].append([key, value.strip()])
    return dict(schema="reht2.settings/1", sections=sections)


def compile_asset(ext, data):
    if ext == ".b3d":
        if __package__:
            from .scene_codec import scene
        else:
            from scene_codec import scene
        return scene(data)
    if ext in (".mid", ".wav", ".mp3"):
        valid = {".mid": data[:4] == b"MThd",
                 ".wav": data[:4] == b"RIFF" and data[8:12] == b"WAVE",
                 ".mp3": data[:3] == b"ID3" or (len(data) > 1 and data[0] == 255 and data[1] & 224 == 224)}
        require(valid[ext], "Неизвестный формат звука")
        return data
    if ext in (".bne", ".avi"):
        require(data[:4] == b"RIFF" and data[8:12] == b"AVI " and
                8 + struct.unpack_from("<I", data, 4)[0] <= len(data), "Ожидается AVI")
        return data
    if ext in (".sft", ".fon"):
        return font(data, ext == ".sft")
    converters = {".raw": heightfield, ".res": library, ".ovl": overlay, ".txt": locale, ".ini": settings}
    result = converters[ext](data)
    return encode(result) if isinstance(result, dict) else result
