"""Read the cockpit transform of this run's own Wine child, inside the offline lab."""
import math
import os
from pathlib import Path
import struct


# Localized to these two PE images. Never pass addresses to reHT2.
CAMERA = {
    "4412a5f695dd016c9f92185b7d2d0be8ad3be787bfe2d77908f5b4d171eedd86": 0x695930,
    "31fbd1dbbe7706183f09a3688482791255db2bfb557c02675374b96796ce2ebd": 0x6969d0,
}


class Cockpit:
    def __init__(self, app, exe_hash):
        child = Path("/proc")/str(app.pid)
        if (app.poll() is not None or (child/"comm").read_text().strip() != "king.exe"
                or int((child/"stat").read_text().split()[3]) != os.getpid()
                or os.environ.get("DISPLAY") != ":73" or not Path("/run/.containerenv").exists()):
            raise ValueError("requires private game child")
        self.offset = CAMERA[exe_hash]
        self.stream = (child/"mem").open("rb", buffering=0)
        x, y, z, h = self.pose()
        if math.hypot(x+3017, y+4616) > 4 or not 19 < z < 25 or abs(h) > .05:
            self.stream.close()
            raise ValueError("unexpected spawn or camera")

    def pose(self):
        m = struct.unpack("<12f", os.pread(self.stream.fileno(), 48, self.offset))
        if not (all(math.isfinite(f) for f in m) and .95 < math.hypot(*m[3:6]) < 1.05):
            raise ValueError("invalid view transform")
        return (*m[9:12], math.atan2(m[4], m[3]))
