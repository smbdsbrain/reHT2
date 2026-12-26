"""Freight regression checks run without an installation or a graphics driver."""
import copy
import json
import math
from pathlib import Path
import struct
import unittest

from ref_freight import check
from ref_inputs import digest
from reference.waybill import inspect, xai

EVIDENCE = Path(__file__).resolve().parents[1]/"coverage/evidence"


def wallet(count):
    # Synthetic tagged record with one owner. No game bytes needed.
    def tag(kind, payload):
        return struct.pack("<4sI", kind, len(payload))+payload

    value = bytearray(252+120*count)
    struct.pack_into("<I", value, 244, count)
    if count:
        struct.pack_into("<3I", value, 248, 7, 5, 1)
        struct.pack_into("<6d", value, 292, 5, 320, .75, 710, 10, 700)
        struct.pack_into("<d", value, 344, 6500)
    vehicle = tag(b"PVEH", value)
    cash = tag(b"SBLK", bytes(72)+struct.pack("<d", 450)+tag(b"GILT", b""))
    player = tag(b"PLYR", b"$$$_LIVE_0_0\0"+tag(b"PLYD", vehicle+tag(b"DSST", bytes(4))+cash))
    return tag(b"TOTL", tag(b"GLBL", bytes(100))+bytes(3)+tag(b"PLRS", player))


def container():
    data = bytearray(11*512)
    data[:8] = bytes.fromhex("d0cf11e0a1b11ae1")
    struct.pack_into("<3H", data, 26, 3, 65534, 9)
    struct.pack_into("<II", data, 44, 1, 1)
    # The XAI chain starts at 2 and visits the sectors out of file order.
    chain = [2, 4, 3, 5, 9, 6, 8, 7]
    struct.pack_into("<II", data, 512, 0xfffffffd, 0xfffffffe)
    for i, nxt in zip(chain, chain[1:]+[0xfffffffe]):
        struct.pack_into("<I", data, 512+4*i, nxt)
        data[(i+1)*512] = i
    data[1024:1032] = b"X\0A\0I\0\0\0"
    data[1024+66] = 2
    struct.pack_into("<IQ", data, 1024+116, 2, 4096)
    return data


class Freight(unittest.TestCase):
    def test_fragmentation_cycle_and_truncation(self):
        data = container()
        self.assertEqual(list(xai(data)[::512]), [2, 4, 3, 5, 9, 6, 8, 7])
        for bad in (data[:-1], data[:-512], data[512:], b""):
            with self.assertRaises(ValueError):
                xai(bad)
        struct.pack_into("<I", data, 512+4*4, 2)
        with self.assertRaises(ValueError):
            xai(data)

    def test_order_and_empty_wallet(self):
        charged = inspect(wallet(1))
        self.assertEqual(charged["integrity"], .75)
        self.assertEqual(charged["quantity"], 5)
        self.assertEqual(charged["metres"], 6500)
        self.assertEqual(inspect(wallet(0))["cash"], charged["cash"])
        for bad in (wallet(2), wallet(1)[:-10], wallet(0).replace(b"GILT", b"FAKE"),
                    wallet(1).replace(struct.pack("<d", .75), struct.pack("<d", math.nan))):
            with self.assertRaises(ValueError):
                inspect(bad)

    def test_reference_and_negative_controls(self):
        merged = json.loads((EVIDENCE/"freight-reht2.json").read_bytes())
        self.assertEqual(set(merged["binaries"]), {"win32", "win64", "linux64"})
        for ed in ("gog", "steam"):
            source = EVIDENCE/f"freight-{ed}.json"
            record = json.loads(source.read_bytes())
            port = merged["results"][ed]
            self.assertEqual(digest(source), port["reference"])
            saves = record["saves"]
            check(saves)
            for name in ("paid", "again", "minus-paid", "minus-again", "before"):
                altered = copy.deepcopy(saves)
                altered[name]["cash"] += 1
                with self.assertRaises(ValueError):
                    check(altered)
            charge = saves["paid"]["cash"]-saves["idle"]["cash"]
            fine = saves["minus-idle"]["cash"]-saves["minus-paid"]["cash"]
            self.assertEqual(saves["paid"]["cash"], record["replay"]["paid"])
            self.assertEqual(saves["minus-paid"]["cash"], record["replay"]["cancelled"])
            self.assertAlmostEqual(charge, saves["load"]["rate"]-fine*(1-saves["idle"]["integrity"]))
            self.assertEqual(round(-fine*100), port["drop"]["paid_cents"])
            self.assertEqual(round(charge*100), port["invoice"]["paid_cents"])
            self.assertEqual(port["way"]["receipt"], record["panel"]["receipt"])
            self.assertLessEqual(abs(port["way"]["delta_cents"]), 20)
            self.assertEqual(port["missing"], "invalid_waybill")
            for key in ("up", "kickdown"):
                def error(mode):
                    return sum(abs(p["hud"]-p[mode]["peak"]) for p in port["keys"][key])
                self.assertLess(error("keys"), error("flat"))
            self.assertEqual(len(port["keys"]["loaded"]), 2)


if __name__ == "__main__":
    unittest.main()
