import unittest

from compare_north import HZ, NORTH, Y, compare, ref, retreat, sample_commands, validate


class NorthTests(unittest.TestCase):
    def setUp(self):
        def positions(start,end):
            return [dict(vehicle=k,points=[[start,500000,Y-1],[end,500000,Y]])
                    for k in (72,86,94,80,92)]
        self.source=positions(2000,2400)
        self.game=positions(2399,2400)

    def test_exact(self):
        self.assertTrue(all(r["result"]=="inside" for r in compare(self.game,self.source)))
        for tick,signed in ((2000,-1),(2001,0),(2400,0),(2401,1)):
            a,b=self.game[0]["points"]
            a[0],b[0]=tick-1,tick
            self.assertEqual(compare(self.game,self.source)[0]["gap_ticks"],signed)

    def test_road(self):
        self.game[0]["points"][1][1]=1000000
        self.assertEqual(compare(self.game,self.source)[0]["result"],"other_road")
        self.game[0]["points"][0][2]=Y
        with self.assertRaises(ValueError):
            compare(self.game,self.source)

    def test_missing(self):
        with self.assertRaises(ValueError):
            compare(self.game[:-1],self.source)
        self.game.reverse()
        with self.assertRaises(ValueError):
            compare(self.game,self.source)
        self.game.reverse()
        self.game[0]["points"][0][0]-=1
        with self.assertRaises(ValueError):
            compare(self.game,self.source)

    def test_replay(self):
        lines=["Num+",f"{3*HZ} Up Left","Num-"]
        self.assertEqual(list(sample_commands(lines,set())),
                         ["Num+","119 Up Left","120 Up Left","120 Up Left","1 Up Left","Num-"])
        self.assertEqual(list(sample_commands(lines,{1})),
                         ["Num+","119 Up Left"]+["1 Up Left"]*HZ+["120 Up Left","1 Up Left","Num-"])

    def test_retreat(self):
        self.assertEqual(retreat([[1,0,6],[2,0,7]]),[])
        self.assertEqual(retreat([[1,0,9],[2,0,6],[3,0,1],[4,0,15]]),[[1,0,9],[3,0,1]])
        source=ref.load(NORTH)
        a,b=next(r["south"] for r in source["runs"]["steam"]["wave14route"] if r["vehicle"]==80)
        self.assertEqual(a[2]-b[2],1087906)

    def test_load_profile(self):
        joint=ref.EVIDENCE/"rescue-reht2.json"
        report=ref.load(ref.EVIDENCE/"north-power.json")
        validate(report,joint)
        with self.assertRaises(ValueError):
            validate(report)
        with self.assertRaises(ValueError):
            validate(ref.load(ref.EVIDENCE/"north-reht2.json"),joint)
        report["programs"]["win32"]=report["programs"]["linux64"]
        with self.assertRaises(ValueError):
            validate(report,joint)

    def test_evidence(self):
        data=ref.load(ref.EVIDENCE/"north-reht2.json")
        validate(data)
        self.assertEqual(data["programs"],ref.load(ref.EVIDENCE/"approach-reht2.json")["programs"])
        data["results"]["steam"]["ai02"]["verdict"][0]["gap_ticks"]+=1
        with self.assertRaises(ValueError):
            validate(data)


if __name__=="__main__":
    unittest.main()
