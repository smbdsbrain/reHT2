import copy
import unittest

from compare_radio import actors, compare, encode, interleave, predict, ref, validate, MARKET


class RadioTests(unittest.TestCase):
    def setUp(self):
        self.rows=[dict(vehicle=64,kind=1,flags=1,xyz=(0,0,0)),dict(vehicle=55),
                   dict(kind=5,flags=128,xyz=(0,0,2)),
                   dict(kind=6,flags=64,xyz=(0,1,0)),
                   dict(kind=2,flags=128,xyz=(0,99,0)),
                   dict(kind=2,flags=64,xyz=(60,80,0)),
                   dict(kind=2,flags=0,xyz=(0,0,100.001)),
                   dict(kind=2,flags=128,xyz=(-99,0,0))]
        self.scene=actors(self.rows)

    def test_roles(self):
        result,count=predict(self.scene)
        self.assertEqual(count,5)
        self.assertEqual(result["selected"],8)
        self.assertEqual(result["stations"],[["police",3,2000,0],["mafia",4,1000,0],
                                             ["rival",8,99000,0],["dealer",6,100000,0]])
        self.assertTrue(encode([self.scene]).startswith(b"1\n7 0 0 0\n1 4 "))
        self.assertNotIn(b"police",encode([self.scene]))

    def test_empty(self):
        scene=actors(self.rows[:2])
        self.assertEqual(predict(scene),({"mode":"tuning","selected":None,"stations":[]},0))
        with self.assertRaises(ValueError):
            actors(self.rows[2:])

    def test_wrong_identity(self):
        result,_=predict(self.scene)
        reply={"profile":"radio-v1","samples":[copy.deepcopy(result)]}
        correct=compare([self.scene],reply)
        self.assertEqual((correct["competing"],correct["multiple"],correct["misses"]),(1,1,0))
        reply["samples"][0]["stations"][2][1]=5
        self.assertEqual(compare([self.scene],reply)["misses"],1)
        reply["samples"]=[]
        with self.assertRaises(ValueError):
            compare([self.scene],reply)

    def test_live(self):
        commands=["Num+","12 Up Right","10 Down Centre","Num-"]
        self.assertEqual(interleave(commands,"toggle@1 call@7 scan@7 back@13 toggle@24"),
                         b"Num+\nCB toggle\n6 Up Right\nCB call\nCB scan\n6 Up Right\nCB back\n"
                         b"10 Down Centre\nNum-\nCB toggle\n")
        for keys in ("next@25","toggle@6 back@5"):
            with self.assertRaises(ValueError):
                interleave(commands,keys)

    def test_intermediate_contact(self):
        data=ref.load(ref.EVIDENCE/"radio-reht2.json")["results"]
        data["steam"]["trip"]["events"][6]["selected"]=129
        with self.assertRaises(ValueError):
            validate(data,ref.load(MARKET))

    def test_brief_return(self):
        data=ref.load(ref.EVIDENCE/"radio-reht2.json")["results"]
        trip=data["steam"]["trip"]
        first,short,last=[r for r in trip["events"] if r["command"]=="refresh"]
        self.assertEqual([r["selected"] for r in (first,short,last)],[5,6,129])
        self.assertEqual(last["tick"]-short["tick"],12)
        point=next(r for r in trip["ranges"] if r[0]==short["tick"])
        point[2]=100001
        with self.assertRaises(ValueError):
            validate(data,ref.load(MARKET))

    def test_evidence(self):
        data=ref.load(ref.EVIDENCE/"radio-reht2.json")["results"]
        expected=ref.load(MARKET)
        validate(data,expected)
        data["steam"]["runs"]["ai02"]["samples"]+=1
        with self.assertRaises(ValueError):
            validate(data,expected)


if __name__=="__main__":
    unittest.main()
