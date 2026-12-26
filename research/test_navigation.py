import struct
import unittest

from compare_navigation import (CONTROL, PLAYER, check_lanes, compare, decode, ref, validate, verify_matrix)

REPORT=ref.EVIDENCE/"navigation-reht2.json"
JOINT=ref.EVIDENCE/"rescue-reht2.json"


def list_of(*entries):
    data=b"".join(struct.pack("<iiidiiii",0,node,edge,value,0,0,0,key)
                  for node,edge,value,key in entries)
    return struct.pack("<4sII",b"DSST",len(data)+4,len(entries))+data


class NavigationTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(REPORT)
        self.trip=self.report["results"]["steam"]["wave14route"]

    def test_destinations(self):
        main=(664,-1,0,1)
        extra=(-1,804,.04,2)
        road=struct.pack("<iid",-1,838,.25)
        state=struct.pack("<dB",-10610.651,1)
        self.assertEqual(decode(80,list_of(main,extra),road,state),[80,10610651,838,1,804])
        self.assertEqual(decode(80,list_of(main),road,state)[-1],-1)
        for entries in [list_of(),list_of(extra),list_of(main,main),list_of(main,extra)[:-1],
                        list_of((663,-1,0,1)),list_of(main,(-1,804,1.5,2))]:
            with self.assertRaises(ValueError):
                decode(80,entries,road,state)
        with self.assertRaises(ValueError):
            decode(PLAYER,list_of(main),road,state)
        with self.assertRaises(ValueError):
            decode(80,list_of(main),road,struct.pack("<dB",float("nan"),1))

    def test_threshold(self):
        observations={"rows":[[i,PLAYER,3000] for i in range(20)]}
        scores=[1000,5000]+[3000]*17+[None]
        verdict=compare(observations,scores)
        self.assertTrue(verdict["met"])
        self.assertEqual(verdict["outliers"],[[PLAYER,19,None]])
        scores[1]+=1
        self.assertFalse(compare(observations,scores)["met"])
        with self.assertRaises(ValueError):
            compare(observations,scores[:-1])

    def test_order_diagnostic_is_separate(self):
        records={"rows":[[0,PLAYER,10],[0,80,11],[1,PLAYER,100],[1,80,100]]}
        verdict=compare(records,[10,9,100,100])
        self.assertEqual((verdict["ordered"],verdict["pairs"]),(1,2))
        self.assertTrue(verdict["met"])

    def test_turn(self):
        path=ref.load(CONTROL)["runs"]["steam"]["wave14route"]["rows"]
        detour=[(row[0],value-row[2]) for row,value in zip(path,self.trip["scores"])
                if row[1]==80 and row[3]==838]
        self.assertEqual(detour,[(82388,0),(86740,1),(90142,0)])
        check_lanes(self.trip["probes"])
        self.trip["probes"][0]["exit"][1]=800
        with self.assertRaises(ValueError):
            validate(self.report,JOINT)

    def test_outlier(self):
        self.trip["scores"][-1]=None
        with self.assertRaises(ValueError):
            validate(self.report,JOINT)

    def test_drive(self):
        validate(self.report,JOINT)
        self.trip["changed"].clear()
        with self.assertRaises(ValueError):
            validate(self.report,JOINT)

    def test_matrix(self):
        path=ref.EVIDENCE.parent/"results.tsv"
        verify_matrix(self.report,path)
        self.trip["verdict"]["met"]=False
        with self.assertRaises(ValueError):
            verify_matrix(self.report,path)

    def test_program(self):
        self.report["programs"]["win32"]=self.report["programs"]["win64"]
        with self.assertRaises(ValueError):
            validate(self.report,JOINT)


if __name__=="__main__":
    unittest.main()
