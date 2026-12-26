import struct
import unittest

from compare_race import accepted, award_result, count_starts, grid_args, interval_delta, manifests, ref, SOURCE, verdict
from compare_race import pass_result, pass_trace, approach_trace, approach_result, APPROACH


def block(tag, payload):
    return struct.pack("<4sI",tag,len(payload))+payload


def sample(x=10., *, account=b"", idle=False):
    order = bytearray(372)
    struct.pack_into("<I",order,0,72)
    struct.pack_into("<I",order,244,1)
    struct.pack_into("<5I",order,248,26,9,3,0,283)
    struct.pack_into("<2d",order,292,2.25,99.)
    struct.pack_into("<dId",order,332,105.,1,1000.)
    driver = bytes(80)+block(b"GILT",bytes(3))+b"\0"+struct.pack("<I",2)+b"a\0"
    driver += bytes(48)+struct.pack("<3d",x,11.,12.)
    if idle:
        order=order[:252]
        struct.pack_into("<I",order,244,0)
    payload = block(b"PVEH",order)+block(b"DSST",bytes(4))+block(b"SBLK",driver+account)
    person = block(b"PLYR",b"name\0"+block(b"PLYD",payload))
    return block(b"TOTL",block(b"GLBL",bytes(1))+bytes(3)+block(b"PLRS",person+bytes(-len(person)%4)))


class RaceTests(unittest.TestCase):
    def test_driver_coordinates(self):
        row, = manifests(sample(),positions=True)
        self.assertEqual(row["vehicle"],72)
        self.assertEqual(row["xyz"],(10.,11.,12.))

    def test_bounded_blocks(self):
        data = sample()
        for bad in (data[:-1], data.replace(b"DSST",b"ABCD"),data.replace(b"GILT",b"ABCD"),
                    data.replace(b"SBLK",b"ABCD"),data.replace(b"\x02\0\0\0a\0",b"\xff\0\0\0a\0"),
                    sample(float("inf")),sample(float("nan"))):
            with self.assertRaises(ValueError):
                list(manifests(bad,positions=True))

    def test_account_with_and_without_order(self):
        tail=bytes(26)+struct.pack("<I",2)+bytes(40)+struct.pack("<I2d",2,550.,600.)
        for idle in (True,False):
            data=sample(account=tail,idle=idle)
            row,=manifests(data,accounts=True)
            self.assertEqual(row["licences"],(550.,600.))
            self.assertEqual(row["cash"],0.)
            self.assertEqual("node" in row,not idle)
            self.assertEqual(len(list(manifests(data))),int(not idle))
            if not idle:
                plain,=manifests(data)
                self.assertNotIn("_driver",plain)
                self.assertNotIn("cash",plain)

    def test_bounded_account(self):
        base=bytes(50)
        for tail in (b"",bytes(26)+bytes([255])*4+bytes(80),
                     base+struct.pack("<I",1025),base+struct.pack("<Id",2,12.),
                     base+struct.pack("<Id",1,float("nan"))):
            with self.assertRaises(ValueError):
                list(manifests(sample(account=tail),accounts=True))

    def test_winner_identity(self):
        observed=dict(grid=[dict(vehicle=72),dict(vehicle=92)])
        sample=dict(winner=92,player_licences=0,
                    transitions=[dict(vehicle=v,rate_cents=1000) for v in (72,92)])
        win=dict(driver=2,tick=5,licence_until=15,active=1)
        actual=dict(tick=15,finish=[10,5],rival_micro=[10000000,15000000],first_delivery=win)
        self.assertTrue(award_result(actual,observed,sample)["award_match"])
        self.assertFalse(award_result(actual,observed,dict(sample,winner=72))["award_match"])
        self.assertFalse(award_result(actual,observed,dict(sample,player_licences=1))["award_match"])
        for bad in (dict(actual,finish=[5,5]),dict(actual,rival_micro=[15000000]*2),
                    dict(actual,first_delivery=dict(win,active=0)),
                    dict(actual,first_delivery=dict(win,licence_until=5))):
            with self.assertRaises(ValueError):
                award_result(bad,observed,sample)

    def test_interval(self):
        row = dict(last_active=120,first_absent=240)
        self.assertEqual([interval_delta(t,row) for t in (119,120,121,240,241)],[-2,-1,0,0,1])
        self.assertEqual(interval_delta(250000,dict(row,first_absent=None)),0)

    def test_no_outcome_leak(self):
        row = dict(slot=24,start=120,xyz=(1,2,3),last_active=300,first_absent=400)
        self.assertEqual(grid_args([row]),["--race","--entrant","24","120","1","2","3"])
        self.assertEqual(grid_args([row]),grid_args([dict(row,rank=5,first_absent=None)]))

    def test_admission(self):
        points = [[1,3],[300,4],[840,5]]
        self.assertEqual(count_starts([1,1,1,300,840,0],points),[3,4,5])
        self.assertEqual(count_starts([1,1,1,301,900,0],points),[3,3,4])

    def test_pass_trace(self):
        sample = dict(pair=[80,92],points=[[121,-80000],[900,50000]])
        original = dict(grid=[dict(vehicle=80),dict(vehicle=92)])
        positions = [[0,-1,-1],[120,3000,2400],[480,6000,5500],[840,8000,8900],[960,9500,9700]]
        trace = pass_trace(positions,sample,1000)
        self.assertTrue(pass_result(trace,original,sample))
        self.assertEqual(trace["first_ahead"],840)
        late = [[0,20,10],[600,30,15],[1200,40,45]]
        early = dict(sample,points=[[121,-2],[521,-3]])
        self.assertIsNone(pass_trace(late,early,1200)["first_ahead"])
        with self.assertRaises(ValueError):
            pass_trace(positions,sample,945)
        self.assertFalse(pass_result(trace,original,dict(sample,points=[[121,-80000],[900,-10]])))
        with self.assertRaises(ValueError):
            pass_trace(positions[2:],sample,1000)
        with self.assertRaises(ValueError):
            pass_result(trace,original,dict(sample,pair=[92,80]))

    def test_ambiguous_pass(self):
        sample = dict(pair=[1,2],points=[[410,100],[600,500]])
        original = dict(grid=[dict(vehicle=1),dict(vehicle=2)])
        for first in (10,20):
            trace = pass_trace([[30,20,first],[600,180,210]],sample,700)
            self.assertFalse(pass_result(trace,original,sample))
        with self.assertRaises(ValueError):
            pass_trace([[20,10,20],[650,300,400]],sample,700)

    def test_approach(self):
        points=[dict(tick=1200,positions=[[92,2200000],[94,2150000],[72,2120000]])]
        original={"grid":[dict(vehicle=v,start=10) for v in (72,94,92)]}
        frames=[[t,0,0,0,10,20,30] for t in (1160,1240)]
        result=lambda trace:approach_result(trace,original,[2200]*3,points)["approach_match"]
        trace=approach_trace(frames,points)
        self.assertTrue(result(trace))
        trace[0][1][2]=30
        self.assertFalse(result(trace))
        trace[0][1][2]=40
        self.assertFalse(result(trace))
        with self.assertRaises(ValueError):
            approach_trace(frames[:1],points)
        with self.assertRaises(ValueError):
            approach_result(trace,original,[2200,1240,2200],points)
        early=approach_result(trace,original,[2200,1240,2200],points,record_early_finish=True)
        self.assertFalse(early["approach_match"])
        self.assertIsNone(early["approach_order"][0][1])
        trace[0][1][0]=2000
        with self.assertRaises(ValueError):
            result(trace)

    def test_approach_evidence(self):
        source=ref.load(APPROACH)["runs"]
        for ed,groups in ref.load(ref.EVIDENCE/"approach-reht2.json")["results"].items():
            for series,actual in groups.items():
                original=ref.load(SOURCE)["runs"][ed][series]
                outcome=approach_result(actual["approach_trace"],original,actual["finish"],source[ed][series])
                for k,v in outcome.items():
                    self.assertEqual(v,actual[k])

    def test_perturbations(self):
        from probe_convoy import validate
        data=ref.load(ref.EVIDENCE/"approach-perturbed.json")
        self.assertEqual(data["programs"],ref.load(ref.EVIDENCE/"approach-reht2.json")["programs"])
        probes=data["probes"]
        validate(probes)
        first=probes["ai02"]
        first[0]["winner"]=-1
        with self.assertRaises(ValueError):
            validate(probes)
        first.pop(0)
        with self.assertRaises(ValueError):
            validate(probes)

    def test_probe_approach(self):
        from probe_convoy import validate
        rows=ref.load(ref.EVIDENCE/"approach-perturbed.json")["probes"]
        validate(rows)
        rows["ai02"][0]["approach_trace"][0][1][2]+=1000000
        with self.assertRaises(ValueError):
            validate(rows)

    def test_strict_primary(self):
        report = {"results": {ed:{s:{"outcome":ed=="steam","award_match":True,"pass_match":True,"approach_match":True,"intervals_ok":5,"dispatch":{"match":ed=="steam"}} for s in ("ai02","wave14route")}
                              for ed in ("steam","gog")}}
        self.assertTrue(accepted(report))
        self.assertTrue(accepted(report,check_intervals=True))
        self.assertTrue(accepted(report,strict=True))
        self.assertTrue(accepted(report,check_passes=True))
        report["results"]["steam"]["ai02"]["pass_match"]=False
        self.assertFalse(accepted(report,check_passes=True))
        self.assertFalse(accepted(report,strict=True))
        report["results"]["steam"]["ai02"]["pass_match"]=True
        self.assertTrue(accepted(report,check_approach=True))
        report["results"]["steam"]["ai02"]["approach_match"]=False
        self.assertFalse(accepted(report,check_approach=True))
        self.assertFalse(accepted(report,strict=True))
        report["results"]["steam"]["ai02"]["approach_match"]=True
        self.assertTrue(accepted(report,check_awards=True))
        report["results"]["steam"]["ai02"]["award_match"]=False
        self.assertFalse(accepted(report,check_awards=True))
        self.assertFalse(accepted(report,strict=True))
        report["results"]["steam"]["ai02"]["intervals_ok"]=3
        self.assertTrue(accepted(report))
        self.assertFalse(accepted(report,check_intervals=True))
        self.assertFalse(accepted(report,strict=True))
        report["results"]["steam"]["ai02"]["intervals_ok"]=5
        report["results"]["steam"]["ai02"]["dispatch"]["match"]=False
        self.assertFalse(accepted(report))
        report["results"]["steam"]["ai02"]["dispatch"]["match"]=True
        report["results"]["steam"]["ai02"]["outcome"]=False
        self.assertFalse(accepted(report))

    def test_distinct_checks(self):
        original = ref.load(SOURCE)["runs"]["steam"]["wave14route"]
        actual = dict(original,finish=[1]*5)
        self.assertTrue(verdict(actual,original)["outcome"])
        self.assertEqual(verdict(actual,original)["intervals_ok"],0)
        for field in ("rank","ahead","integrity_ppb","net_cents"):
            bad = dict(actual)
            bad[field] += 1
            self.assertFalse(verdict(bad,original)["outcome"])
        with self.assertRaises(ValueError):
            verdict(dict(actual,finish=[]),original)


if __name__=="__main__":
    unittest.main()
