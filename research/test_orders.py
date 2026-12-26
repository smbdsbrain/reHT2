import struct
import unittest

from compare_orders import manifests, validate_terms


def block(name, payload):
    return struct.pack("<4sI",name,len(payload))+payload


def sample(count=1, padding=0):
    payload = bytearray(372)
    struct.pack_into("<I",payload,0,6)
    struct.pack_into("<I",payload,244,count)
    struct.pack_into("<5I",payload,248,3,7,5,0,19)
    struct.pack_into("<2d",payload,292,2.25,99.)
    struct.pack_into("<dId",payload,332,105.,1,1000.)
    driver = block(b"PLYR",b"A0\0"+block(b"PLYD",block(b"PVEH",payload)))
    return block(b"TOTL",block(b"GLBL",bytes(1))+bytes(3)+block(b"PLRS",driver+bytes([padding])))


class OrderTests(unittest.TestCase):
    def test_exact_record(self):
        record, = manifests(sample())
        self.assertEqual(record,dict(vehicle=6,cargo=3,target=7,source=5,node=19,
                                     quantity=2.25,rate=99.,duration=105.,metres=1000.))

    def test_refuse_truncated_or_ambiguous(self):
        valid = sample()
        for bad in (valid[:-1],valid+b"\0",sample(count=2),sample(padding=1),
                    valid.replace(b"PVEH",b"SVEH"),valid.replace(b"PLYD",b"????"),
                    valid.replace(struct.pack("<d",99.),struct.pack("<d",float("nan")))):
            with self.assertRaises(ValueError):
                list(manifests(bad))

    def test_reject_false_match(self):
        row = dict(role="other",slot=3,key="TEST",cargo=2,depot="0401",target=9,quantity=10.,
                   rate=50.,duration=45.,metres=430.,derived_kg=10.,derived_m3=2.,
                   mass_fill=.42,volume_fill=.85)
        card = {"from":"0401","to":"0900","cargo":"TEST","cargo_id":2,"truck":3,"quantity":10.,
                "rate":50.,"duration_s":45.,"priced_m":430.,"kg_exact":10.,"volume_l":2000.,
                "limit":"volume"}
        self.assertEqual(max(validate_terms(row,card,card).values()),0)
        for key in ("quantity","rate","priced_m","duration_s","kg_exact","volume_l","truck","cargo_id"):
            altered = dict(card)
            altered[key] += .01
            with self.assertRaises(ValueError,msg=key):
                validate_terms(row,altered,altered)
        for key in ("quantity","rate","slot"):
            rival = dict(card,slot=3)
            rival[key] += 1
            with self.assertRaises(ValueError,msg=key):
                validate_terms(dict(row,role="rival"),card,rival)


if __name__=="__main__":
    unittest.main()
