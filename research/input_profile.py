"""Independent TECH and WAY inventory for the optional installation tests."""
from collections import Counter
import hashlib
import struct


def tech(b):
    # This profile checks only the first table in the two observed distributions.
    if len(b) < 57 or struct.unpack_from("<I", b)[0] != 13:
        raise ValueError("unexpected TECH header")
    stride, count = struct.unpack_from("<II", b, 21)
    if stride != 2416 or not 1 <= count <= 80 or len(b) < 57 + 80 * stride:
        raise ValueError("unexpected TECH table")
    rows = [57 + i * stride for i in range(count)]
    gears = Counter(struct.unpack_from("<I", b, r + 144)[0] for r in rows)
    mass = [struct.unpack_from("<f", b, r + 96)[0] for r in rows]
    return ({"bytes": len(b), "stride": stride, "count": count, "gears_u32": gears,
             "duplicate_count_matches": struct.unpack_from("<I", b, 53)[0] == count,
             "zero_unused": not any(b[57 + count * stride:57 + 80 * stride]),
             "after_table_bytes": len(b) - 57 - 80 * stride,
             "sha256": hashlib.sha256(b).hexdigest()}, mass)


def way(b):
    if len(b) < 8 or b[:4] != b"WTWR" or struct.unpack_from("<I", b, 4)[0] != len(b) - 8:
        raise ValueError("invalid WAY root")
    counts = Counter()

    def chunks(pos, end, depth):
        if depth > 16:
            raise ValueError("unexpected WAY depth")
        while pos < end:
            if end - pos < 8:
                raise ValueError("truncated chunk header")
            tag, n = struct.unpack_from("<4sI", b, pos)
            pos += 8
            padded = n + (-n % 4)
            if padded > end - pos:
                raise ValueError("truncated chunk payload")
            counts[tag.decode("ascii")] += 1
            if tag in (b"GDAT", b"GROM", b"RNOD", b"RSEG"):
                chunks(pos, pos + n, depth + 1)
            pos += padded

    chunks(8, len(b), 0)
    return counts
