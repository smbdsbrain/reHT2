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
    require(0 < w <= 8192 and 0 < h <= 8192 and desc & 32, "Ориентация или размер текстуры")
    result = dict(width=w, height=h)
    start = 18 + extra
    if typ == 1 and pal == 1 and depth == 8 and n == 256 and bits == 24:
        colors = data[start:start+768]
        table = []
        for b, g, r in struct.iter_unpack("BBB", colors):
            table.append(struct.pack("<H", (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3)))
        start += 768
        pixels = b"".join(table[i] for i in data[start:start+w*h])
        result["format"] = "rgb555"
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
    require("format" in result and len(pixels) == w*h*2, "Неполная текстура")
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
                elif kind == "clips":
                    require(body[:4] == b"RIFF" and body[8:12] == b"WAVE", "Формат звука")
                    obj["wav"] = doc.add(body)
                elif kind == "palettes":
                    rgb = next(v for k,v in chunks(body,8,len(body)) if k==b"PALT")
                    require(len(rgb)==768, "Длина палитры")
                    obj["rgb"] = doc.add(rgb)
                dest.append(obj)
    return doc.pack()
