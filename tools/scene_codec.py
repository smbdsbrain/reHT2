"""Import scene graphs. Each node has independent columns and ordered child groups."""
import struct

if __package__:
    from .resource_codec import Bundle, require
else:
    from resource_codec import Bundle, require


KINDS = """placeholder camera partition group instance attachment mesh mesh_local
faces lod_plane lod_sphere lod_cylinder plane point sphere sphere_outside cylinder cylinder_outside animation
room path switch lod_angle hull space emitter cull sprite glow fade portal
sprite_lod reserved32 light dots triangles mesh_extended mesh_local_extended
reserved38 environment generator region""".split()


class Scene:
    def __init__(self, source):
        self.data = source
        self.pos = 0
        self.names = {}
        self.types = {}
        self.nodes = bytearray()

    def take(self, n):
        pos = self.pos
        self.pos += n
        require(n >= 0 and self.pos <= len(self.data), f"Граница сцены {pos}+{n}")
        return self.data[pos:self.pos]

    def word(self):
        return struct.unpack("<i", self.take(4))[0]

    def name(self):
        return self.take(32)[:31].split(b"\0", 1)[0].decode("cp1251")

    def ref(self):
        return self.names.setdefault(self.name(), len(self.names))

    def node(self, depth=0):
        name = self.ref()
        kind = self.word()
        require(depth < 256 and 0 <= kind < len(KINDS), f"Тип узла {kind} в {self.pos}")
        op = self.types.setdefault(KINDS[kind], len(self.types))
        refs, ints, floats = [], bytearray(), bytearray()

        def integer(n=1):
            raw = self.take(n*4)
            ints.extend(raw)
            if n == 1:
                return struct.unpack("<i", raw)[0]

        def scalar(n):
            floats.extend(self.take(n*4))

        def names(n):
            refs.extend(self.ref() for _ in range(n))

        def params():
            integer(2)
            integer(integer())

        groups = 0
        if kind not in (0, 1, 19, 23, 25):
            scalar(4)
        if kind == 0:
            self.take(44)
        elif kind == 1:
            names(2)
        elif kind == 2:
            scalar(4)
            groups = 3
        elif kind in (3, 4, 5, 19):
            names({4: 2, 5: 1}.get(kind, 0))
            groups = 1
        elif kind in (6, 7, 36, 37):
            names(2 if kind in (6, 36) else 1)
            fmt = integer() if kind >= 36 else 0
            scalar(integer() * (5 + 2*(fmt >> 8) + {0: 0, 1: 3, 2: 3, 3: 1}[fmt & 255]))
            groups = 1
        elif kind in (8, 35):
            mode = integer() if kind == 35 else 0
            if kind == 35:
                integer()
            for _ in range(integer()):
                if mode == 3:
                    self.take(20)
                    integer(3)
                    continue
                fmt = integer() ^ 1
                scalar(1)
                integer(2)
                uv = 2*(((fmt >> 8) & 255)+1) if fmt & 2 else 0
                color = (3 if fmt & 1 else 1) if fmt & 48 == 48 else 0
                for _ in range(integer()):
                    integer()
                    scalar(uv+color)
        elif kind in (9, 10, 11, 22):
            scalar(8 if kind == 11 else 4)
            groups = 2
        elif 12 <= kind <= 17:
            scalar((4, 0, 4, 4, 8, 8)[kind-12])
            params()
        elif kind == 18:
            names(2)
        elif kind == 20:
            count = integer()
            params()
            scalar(3*count)
        elif kind == 21:
            groups = integer()
            integer()
        elif kind == 23:
            params()
            for _ in range(integer()):
                scalar(3*integer())
        elif kind == 24:
            scalar(8)
            integer()
            groups = 1
        elif kind == 25:
            integer(3)
            names(1)
            scalar(11)
        elif kind == 26:
            scalar(9)
            groups = 1
        elif kind == 27:
            integer()
            scalar(3)
            integer()
        elif kind == 28:
            scalar(3)
            for _ in range(integer()):
                flags = integer()
                self.take(4)
                integer(2)
                scalar(integer() * (2 + (2*((flags >> 8)+1) if flags & 2 else 0)))
        elif kind == 29:
            groups = integer()
            integer()
            scalar(4 + groups)
        elif kind == 30:
            names(1)
            scalar(6)
        elif kind == 31:
            count = integer()
            scalar(4)
            integer()
            scalar(3)
            for _ in range(count):
                scalar(1)
                integer()
        elif kind == 33:
            integer(3)
            scalar(15)
            groups = 1
        elif kind == 34:
            integer()
            for _ in range(integer()):
                scalar(3)
                integer()
        elif kind == 39:
            scalar(1)
            integer()
            scalar(2)
            integer()
            groups = 1
        elif kind == 40:
            names(2)
            params()
        elif kind == 41:
            integer(integer())
            groups = 1
        else:
            raise ValueError(f"Неизвестный тип узла {kind}")
        require(0 <= groups <= 65536, "Количество групп")
        remaining = self.word() if groups else 0
        self.nodes.extend(struct.pack("<6I", op, name, len(refs), len(ints)//4, len(floats)//4, groups))
        self.nodes.extend(struct.pack(f"<{len(refs)}I", *refs))
        self.nodes.extend(ints)
        self.nodes.extend(floats)
        offset = len(self.nodes)
        self.nodes.extend(bytes(groups*4))
        for slot in range(groups):
            if kind == 2 and slot == 1:
                continue
            count = 0
            while remaining or slot != groups-1:
                tag = self.word()
                if tag == 444:
                    break
                require(tag == 333 and remaining > 0, f"Дочерний узел {kind} в {self.pos-4}, маркер {tag}")
                self.node(depth+1)
                require(self.word() == 555, f"Конец узла в {self.pos-4}")
                remaining -= 1
                count += 1
            struct.pack_into("<I", self.nodes, offset+slot*4, count)
        require(remaining == 0, "Число дочерних узлов")

    def compile(self):
        require(len(self.data) >= 24 and self.data[:4].lower() == b"b3d\0", "Сигнатура сцены")
        mats, start = struct.unpack_from("<I4xI", self.data, 8)
        require(start >= 6 and (not mats or mats >= 6), "Смещение разделов сцены")
        self.pos = 4*mats
        materials = [self.name() for _ in range(self.word())] if mats else []
        roots = 0
        if start:
            self.pos = 4*start
            require(self.word() == 111, "Начало графа")
            while True:
                tag = self.word()
                if tag == 222:
                    break
                if tag == 444:
                    continue
                require(tag == 333, "Корень графа")
                self.node()
                require(self.word() == 555, f"Конец корня в {self.pos-4}")
                roots += 1
        result = Bundle("reht2.scene/1")
        result.index.update(materials=materials, names=list(self.names), kinds=list(self.types),
                            roots=roots, nodes=result.add(self.nodes))
        return result.pack()


def scene(data):
    return Scene(data).compile()
