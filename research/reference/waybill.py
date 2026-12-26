"""Small, read-only inspector for the two laboratory F8 layouts (CFB v3, XAI)."""
import hashlib
import math
from pathlib import Path
import struct


def require(ok, message):
    if not ok:
        raise ValueError(message)


def _large_stream(data, name):
    marker = name.encode('utf-16le') + b'\0\0'
    require(512 <= len(data) <= 7_000_000 and len(data) % 512 == 0 and
            data[:8] == bytes.fromhex("d0cf11e0a1b11ae1") and
            struct.unpack_from("<3H", data, 26) == (3, 65534, 9), "unsupported CFB")
    count, first = struct.unpack_from("<II", data, 44)
    require(0 < count <= 109 and struct.unpack_from("<I", data, 72)[0] == 0, "external DIFAT")
    visited = set()

    def sector(i):
        require(i < len(data)//512-1 and i not in visited, "invalid CFB chain")
        visited.add(i)
        return data[(i+1)*512:(i+2)*512]

    fat = []
    for index in struct.unpack_from(f"<{count}I", data, 76):
        fat.extend(struct.unpack("<128I", sector(index)))

    def stream(i):
        result = bytearray()
        while i != 0xfffffffe:
            require(i < len(fat), "missing FAT entry")
            result.extend(sector(i))
            i = fat[i]
        return bytes(result)

    directory = stream(first)
    entries = [struct.unpack_from("<IQ", directory, p+116) for p in range(0, len(directory), 128)
               if directory[p:p+8] == marker and directory[p+66] == 2]
    require(len(entries) == 1, f"expected one {name}")
    start, size = entries[0]
    content = stream(start)
    require(4096 <= size <= len(content) < size+512, f"invalid {name} size")
    return content[:size]


def xai(data):
    return _large_stream(data, "XAI")


def anm(data):
    return _large_stream(data, "anm")


def inspect(data):
    def tag(i, name):
        require(data[i:i+4] == name, f"missing {name!r}")
        size, = struct.unpack_from("<I", data, i+4)
        require(i+8+size <= len(data), "truncated record")
        return i+8+size

    def real(offset):
        v, = struct.unpack_from("<d", data, offset)
        require(math.isfinite(v), "invalid number")
        return v

    require(tag(0, b"TOTL") == len(data), "XAI length")
    end = tag(8, b"GLBL")
    players = end+3
    tag(players, b"PLRS")
    player = players+8
    stop = tag(player, b"PLYR")
    require(data[player+8:player+21] == b"$$$_LIVE_0_0\0", "unexpected player")
    tag(player+21, b"PLYD")
    vehicle = player+29
    tail = tag(vehicle, b"PVEH")
    count, = struct.unpack_from("<I", data, vehicle+252)
    require(count in (0, 1) and tail == vehicle+260+120*count, "unsupported cargo list")
    balance = tag(tail, b"DSST")
    require(tag(balance, b"SBLK") <= stop, "bad wallet")
    tag(balance+88, b"GILT")
    result = dict(count=count, cash=real(balance+80), clock=real(64))
    if count:
        p = vehicle+308
        cargo, target, source = struct.unpack_from("<3I", data, p-52)
        result.update(cargo=cargo, source=source, target=target, quantity=real(p-8),
                      rate=real(p), integrity=real(p+8), duration=real(p+32),
                      remaining=real(p+16)-real(24), metres=real(p+44))
        require(0 <= result["integrity"] <= 1 and result["quantity"] > 0 and
                abs(real(p+16)-real(p+24)-real(p+32)) < 1e-6, "invalid order")
    return result


def snapshot(path):
    path = Path(path)
    require(path.stat().st_size <= 7_000_000, "large save")
    raw = path.read_bytes()
    return dict(sha256=hashlib.sha256(raw).hexdigest(), **inspect(xai(raw)))
