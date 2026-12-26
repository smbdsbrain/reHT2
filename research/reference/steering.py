"""Pure driving policy. The steering guide is smoothed and is never a tariff distance."""
import heapq
from math import atan2, ceil, cos, dist, pi, sin, sqrt
import struct

from check_delivery import chunks, network


def corridor(root):
    docks, graph = network(root)
    edges = {}
    for file in sorted((root/"ENV").glob("*.way")):
        body = dict(chunks(file.read_bytes()))[b"WTWR"]
        for _, container in chunks(dict(chunks(body))[b"GDAT"]):
            for tag, payload in chunks(container):
                if tag == b"RSEG":
                    fields = dict(chunks(payload))
                    pts = list(struct.iter_unpack("<ddd", fields[b"VDAT"][4:]))
                    width, = struct.unpack_from("<d", fields[b"WDTH"])
                    for points in (pts, pts[::-1]):
                        edges[points[0], points[-1]] = points, width
    queue = [(0, docks["0302"], [])]
    seen = set()
    while queue:
        cost, a, path = heapq.heappop(queue)
        if a == docks["0900"]:
            break
        if a in seen:
            continue
        seen.add(a)
        for mm, b, _ in graph[a]:
            heapq.heappush(queue, (cost+mm, b, path+[(a, b)]))
    else:
        raise ValueError("unreachable dock")
    # Preserve the steering trajectory used for the pilot recordings. Even
    # the sharp polyline at the end gets a smooth steering guide here.
    samples = []
    for edge in path:
        points, width = edges[edge]
        if len(points) != 2 and (len(points)-1) % 3:
            raise ValueError("unexpected path controls")
        for i in range(0, len(points)-1, 3):
            pts = points[i:i+4]
            n = ceil(sum(dist(p, q) for p, q in zip(pts, pts[1:])))
            for j in range(n):
                t = j/n
                u = 1-t
                weights = [u**3, 3*t*u*u, 3*t*t*u, t**3] if len(pts) == 4 else [u, t]
                p = [sum(w*q[k] for q, w in zip(pts, weights)) for k in range(3)]
                if not samples or dist(p[:2], samples[-1][:2]) > .75:
                    samples.append(p+[width])
    samples.append([*docks["0900"], 14])
    if len(samples) != 18179:
        raise ValueError("different road inventory")
    return samples


def angle(a):
    return (a+pi) % (2*pi)-pi


class Steering:
    def __init__(self, path):
        self.caution = (0, 0, 22)
        self.path = path
        self.end = len(path)-34
        self.bearings = []
        for i in range(len(path)):
            a, b = path[max(0, i-5)], path[min(len(path)-1, i+5)]
            self.bearings.append(atan2(b[1]-a[1], b[0]-a[0]))

    def locate(self, x, y, hint=None):
        indices = range(len(self.path)) if hint is None else range(max(0, hint-16), min(len(self.path), hint+26))
        return min(indices, key=lambda i: (x-self.path[i][0])**2+(y-self.path[i][1])**2)

    def controls(self, i, x, y, heading, v, rate):
        last = len(self.path)-1
        ahead = min(last, i+int(max(10, 9+v*.85)))
        px, py, _, width = self.path[ahead]
        offset = 2.65 if width < 17 else 3.65
        if ahead < 98:
            offset = .6
        if 4530 < ahead < 4660:
            offset = 1.6
        if 12160 < ahead < 12420:
            offset = 5.8
        if ahead > last-160:
            offset = 0
        h = self.bearings[ahead]
        error = angle(atan2(py-cos(h)*offset-y, px+sin(h)*offset-x)-heading)
        low, high, limit = self.caution
        target = limit if low < i < high else 22.
        for j in range(0, 120, 6):
            k = i+j
            curvature = abs(angle(self.bearings[min(last, k+7)]-self.bearings[min(last, max(0, k-7))]))/14
            target = min(target, sqrt(2.65/max(.0001, curvature)+max(0, j-14)*4.2))
        if i < 111:
            target = min(target, 7.5)
        if 2080 < i < 2220 or 4470 < i < 4700 or 12150 < i < 12390:
            target = min(target, 10.5)
        if 14340 < i < 14510 or abs(error) > .22:
            target = min(target, 8)
        target = min(target, sqrt(max(0, (self.end-i-3)*5)))
        keys = set()
        if v < target-.32:
            keys.add("Up")
            if target >= 10:
                keys.add("Control_L")
        elif v > target+1.3:
            keys.add("Down")
        if abs(error-rate*.34) > .024:
            keys.add("Left" if error > rate*.34 else "Right")
        return keys, error
