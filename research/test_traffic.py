import math
import struct
import unittest

from compare_traffic import (CONTROL, check_trials, compare, continuity, request, turnover, validate,
                             validate_cars, verify_matrix)
from probe_traffic import (ROADS, destination, ref, statistics, validate as census, vehicle_classes, view)
from probe_pace import checkpoints
from compare_traffic_routes import (ACTUAL, ORIGINAL, adjacent, check_matrix, request as path_request,
                                    score, validate as paths, validate_original)
from compare_traffic_lanes import (ACTUAL as LANES, ORIGINAL as POSES, check_matrix as lane_matrix,
                                   request as lane_request, score as lane_score, validate as lanes)
from probe_traffic_edges import REPORT as EDGES, check as check_edge, validate as edges
from probe_traffic_passes import REPORT as PASS_TRIALS, analyse, validate as pass_trials
from probe_traffic_stalls import Observer, REPORT as STALLS, validate as stalls
from probe_traffic_pace import REPORT, measure, quantiles, speeds
from probe_traffic_targets import EVIDENCE, compare_rows, selection, validate as targets


class CensusTests(unittest.TestCase):
    def test_population(self):
        value=ref.load(CONTROL)
        census(value)
        groups=[row["summary"] for runs in value["runs"].values() for row in runs.values()]
        self.assertEqual(sum(r["records"] for r in groups),996)
        self.assertEqual(sum(r["active"] for r in groups),59)
        self.assertEqual(sum(r["facing"] for r in groups),48)
        self.assertTrue(all(len(r["destinations"])==7 for r in groups))

    def test_collision_of_names(self):
        groups=[[64,64,5],[64,7,7],[64,64,7],[7,64,64]]
        self.assertEqual(turnover(groups),3)
        self.assertEqual(turnover(groups[:1]),0)

    def test_independent_view(self):
        a=[10,20,100,math.pi/2]
        self.assertEqual(view(a,[10,32,100,math.pi/2]),[12000,0,0,1])
        self.assertEqual(view(a,[10,32,100,-math.pi/2]),[12000,0,1,0])
        self.assertEqual(view(a,[10,32,104,math.pi/2])[-1],0)

    def test_roles(self):
        items=[("car","dumb"),("car","trucker"),("car",["dumb","trucker"]),
               ("lorry","trucker"),("tractor","trucker"),("semitrailer","trucker"),
               ("lorry",["trucker","mafia"]),("car",["police","dumb"])]
        self.assertEqual(vehicle_classes([{"class":k,"ai_type":r} for k,r in items]),
                         {"0":0,"2":0,"3":1,"4":2})

    def test_ignore_unavailable_pose(self):
        rows=[[150,[[64,1200,None,595],[64,40000,[-100,20,1,0],68]]]]
        r=statistics(rows,{"64":1})
        self.assertEqual((r["records"],r["active"],r["facing"],r["classes"]),(2,1,1,[0,2,0]))

    def test_destination(self):
        data=struct.pack("<4sIIIiidiiii",b"DSST",40,1,0,208,-1,0.,0,0,-1,1)
        self.assertEqual(destination(data),208)
        for record in (data[:-1],data+bytes(1),data[:-4]+bytes(4),data[:8]+bytes(4)+data[12:]):
            with self.assertRaises(ValueError):
                destination(record)

    def test_corrupt_sample(self):
        known=ref.load(CONTROL)
        known["runs"]["steam"]["ai02"]["frames"][0][1].pop()
        with self.assertRaises(ValueError):
            census(known)

    def test_only_poses(self):
        data=[[1,2,3,4,5,6,7,8]]
        self.assertEqual(request(data).split(),[b"1",b"1",b"2",b"3",b"4",b"5",b"6",b"7",b"8"])
        with self.assertRaises(ValueError):
            request([data[0]+[1]])


class TargetTests(unittest.TestCase):
    def test_flag_over_spelling(self):
        point=(4,0,3)
        rows=[(0,"dc","dumb_dc",point),(2,"cb","node_cb08",point)]
        self.assertEqual(selection(rows,{point:2}),[[1,"cb","node_cb08",2]])

    def test_new_driver(self):
        a,b=(12,0,0),(24,0,0)
        nodes=[(2,"A","x",a),(2,"B","y",b)]
        out=compare_rows([[(100110,2,0,a)],[(100110,3,1,b)]],nodes,{0,1},
                         [[1,[[2,0,None,0]]],[2,[[3,0,None,1]]]])
        self.assertEqual(out,dict(same=0,reused=1,switches=[]))

    def test_membership(self):
        value=ref.load(EVIDENCE)
        targets(value)
        value["editions"]["steam"]["nodes"][0][0]=680
        with self.assertRaises(ValueError):
            targets(value)


class PathTests(unittest.TestCase):
    def test_pairs(self):
        a,b=[0,0,0],[1000,0,0]
        self.assertEqual(adjacent([(1,[(11,23,4,a)]),(2,[(11,23,4,b)])]),[[1,2,11,23,4,*a,*b]])
        for driver in [(11,21,4,b),(11,23,5,b),(12,23,4,b)]:
            self.assertEqual(adjacent([(1,[(11,23,4,a)]),(2,[driver])]),[])
        self.assertEqual(adjacent([(1,[(11,23,4,a)]),(2,[]),(3,[(11,23,4,b)])]),[])

    def test_pair_request(self):
        row=[100,130,11001,33,23,1000,2000,3000,0,-12,30]
        self.assertEqual(path_request([row]),b"1\n23 1.000 2.000 3.000 0.000 -0.012 0.030\n")
        with self.assertRaises(ValueError):
            path_request([row[:-1]])

    def test_edges(self):
        sample=[0,150,0,1,100,12000,1]
        self.assertTrue(score([sample]*19+[None])["passed"])
        self.assertFalse(score([sample]*18+[None])["passed"])
        self.assertFalse(score([[*sample[:5],12001,1]])["passed"])
        with self.assertRaises(ValueError):
            score([[0,150,0,1,151,1,1]])

    def test_route_control(self):
        report=ref.load(ACTUAL)
        paths(report)
        check_matrix(report)
        for groups in report["results"].values():
            for row in groups.values():
                self.assertGreater(row["score"]["within"],row["alternate"]["within"])
        report["results"]["steam"]["ai02"]["samples"][0]=None
        with self.assertRaises(ValueError):
            paths(report)

    def test_times(self):
        source=ref.load(ORIGINAL)
        row=source["runs"]["steam"]["wave14route"][0]
        row[1]=row[0]
        with self.assertRaises(ValueError):
            validate_original(source)

    def test_no_hidden_future(self):
        a,b=[101,150,120,23,4,0,0,0,1000,0,0],[150,202,120,23,4,1000,0,0,2000,0,0]
        before={"active":[[5,23,1,0,0,1,4]]}
        after={"active":[[5,23,1,49000,0,1,4]]}
        r=speeds([a,b],[[0,15000,0,1,4900,1,1],None],[(101,10,before),(150,40,after)],{"23":1})
        self.assertEqual(r["after"],1)
        self.assertEqual(r["native"][1],[120000])
        self.assertEqual(r["observed"][1],[12000])
        self.assertEqual(quantiles([10,30,20]),[3,10,20,20,30])

    def test_renewal(self):
        before={"active":[[5,23,1,0,0,1,4]]}
        after={"active":[[5,23,1,49000,0,1,3]]}
        r=speeds([],[],[(101,10,before),(150,40,after)],{"23":1})
        self.assertEqual(r["renewed"],1)
        self.assertEqual(r["native"][1],[])

    def test_pace(self):
        self.assertEqual(ref.load(REPORT),measure())


class LaneTests(unittest.TestCase):
    def test_blind(self):
        r=[100,44,68,1000,2000,3000,1000,-2500,3000,0]
        self.assertEqual(lane_request([r]),b"1\n68 1.000 2.000 3.000\n")
        self.assertEqual(lane_request([r]),lane_request([[200,22,*r[2:6],99,99,99,900]]))

    def test_edge(self):
        r=[100,44,68,1000,2000,3000,1000,-2500,3000,0]
        near=[1,1,12000,1,1000,-500,3000,0]
        self.assertTrue(lane_score([r]*5,[near]*4+[None])["lane"]["passed"])
        self.assertFalse(lane_score([r]*4,[near]*3+[None])["lane"]["passed"])
        near[5]+=1
        self.assertFalse(lane_score([r],[near])["lane"]["passed"])
        near[1]=0
        with self.assertRaises(ValueError):
            lane_score([r],[near])

    def test_measurement(self):
        value=ref.load(LANES)
        lanes(value)
        lane_matrix(value)
        self.assertEqual(sum(len(rows) for runs in ref.load(POSES)["runs"].values() for rows in runs.values()),59)
        value["results"]["steam"]["ai02"]["samples"][0]=None
        with self.assertRaises(ValueError):
            lanes(value)


class PassTests(unittest.TestCase):
    def setUp(self):
        self.report=ref.load(PASS_TRIALS)
        self.runs=self.report["results"]["steam"]

    def test_return(self):
        pass_trials(self.report)
        self.assertLess(self.runs["pass"]["analysis"]["end_mm"],-15000)
        for key in ("abort","return"):
            self.assertGreater(self.runs[key]["analysis"]["end_mm"],10000)
            self.assertTrue(self.runs[key]["passed"])

    def test_false_success(self):
        with self.assertRaises(ValueError):
            analyse(self.runs["return"]["trace"],True)

    def test_false_signal(self):
        self.runs["pass"]["trace"][1][4]=-1
        with self.assertRaises(ValueError):
            pass_trials(self.report)

    def test_teleport(self):
        self.runs["pass"]["trace"][2][8]+=500000
        with self.assertRaises(ValueError):
            pass_trials(self.report)

    def test_density(self):
        self.runs["reduced"]["density"]=12
        with self.assertRaises(ValueError):
            pass_trials(self.report)

    def test_contact_record(self):
        self.runs["previous"]["collisions"]=1
        self.runs["previous"]["impact"]=None
        with self.assertRaises(ValueError):
            pass_trials(self.report)

    def test_incomplete(self):
        del self.runs["contact11"]
        with self.assertRaises(ValueError):
            pass_trials(self.report)

    def test_move(self):
        self.runs["pass"]["trace"][1][5]=4000
        with self.assertRaises(ValueError):
            pass_trials(self.report)


class ConflictTests(unittest.TestCase):
    def setUp(self):
        rows=[[t,0,0,0,-200,0,2000,0,0,0,4,-1,0] for t in range(1320,1801,60)]
        trace=dict(first=1800,kind="traffic",delta_mm_s=400,nearest=2,variant=12,rows=rows)
        self.short=dict(seed=11,tick=3200,margin=dict(min_mm=2800,tick=1800,nearest=2,travel_mm=13000),controls="0"*64,integrity=10**9,collisions=1,trace=trace)

    def test_compare_to_full(self):
        report=ref.load(EDGES)
        edges(report)
        report["results"]["steam"]["contact11"]["integrity"]^=1
        with self.assertRaises(ValueError):
            edges(report)

    def test_approach(self):
        self.assertFalse(check_edge("contact11",self.short))
        self.short["trace"]["rows"].pop(0)
        with self.assertRaises(ValueError):
            check_edge("contact11",self.short)

    def test_lost_contact(self):
        self.short["trace"]=None
        with self.assertRaises(ValueError):
            check_edge("contact11",self.short)
        self.short["collisions"]=0
        self.assertTrue(check_edge("contact11",self.short))

    def test_wait_forever(self):
        self.short.update(trace=None,collisions=0)
        self.short["margin"]["travel_mm"]=0
        self.assertFalse(check_edge("contact11",self.short))

    def test_no_substitution(self):
        self.short["trace"]["rows"][-2][6]+=500000
        with self.assertRaises(ValueError):
            check_edge("contact11",self.short)


class MotionChecks(unittest.TestCase):
    def test_idle(self):
        observe=Observer()
        for i,speed in enumerate([0,999,1000,1000],1):
            observe(120*i,{"active":[[5,23,1,3250,speed]],"contact_ticks":i})
        self.assertEqual(len(observe.rows),1)
        self.assertEqual(observe.rows[0][:2],[480,1])

    def test_travel(self):
        observe=Observer()
        for i,station in enumerate([0,10,19,30],1):
            observe(120*i,{"active":[[5,23,1,station,1200]],"contact_ticks":0})
        self.assertEqual(len(observe.rows),1)
        self.assertEqual(observe.rows[0][0],360)

    def test_straddle(self):
        observe=Observer()
        for tick,station in [(120,0),(150,1500),(210,1500),(230,1500),(240,1520)]:
            observe(tick,{"active":[[5,23,1,station,4000]],"contact_ticks":0})
        self.assertFalse(observe.rows)
        self.assertEqual(len(observe.holds),1)
        self.assertEqual(observe.holds[0][:3],[150,210,0])

    def test_slot_replaced(self):
        observe=Observer()
        for i in [1,2]:
            observe(120*i,{"active":[[i,23,1,310,1000]],"contact_ticks":0})
        self.assertEqual((observe.pairs,observe.rows),(0,[]))
        with self.assertRaises(ValueError):
            observe(480,{"active":[],"contact_ticks":0})

    def test_coverage(self):
        report=ref.load(STALLS)
        stalls(report)
        report["results"]["steam"]["ai02"]["until"]=1200
        with self.assertRaises(ValueError):
            stalls(report)


class DriveTests(unittest.TestCase):
    def setUp(self):
        self.known=ref.load(CONTROL)
        self.report=ref.load(ref.EVIDENCE/"traffic-reht2.json")
        self.row=self.report["results"]["steam"]["wave14route"]
        self.frames=self.known["runs"]["steam"]["wave14route"]["frames"]

    def test_build(self):
        validate(self.report)
        verify_matrix(self.report)

    def test_targeting(self):
        self.row["scan"][0][2]^=1
        with self.assertRaises(ValueError):
            compare(self.row,self.frames,self.known["classes"])

    def test_missing(self):
        self.row["drive"]["samples"].pop()
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_identity(self):
        stream=self.row["drive"]["samples"][0][2]
        stream["active"][1][0]=stream["active"][0][0]
        with self.assertRaises(ValueError):
            validate_cars(stream,self.known["classes"])

    def test_signals(self):
        stream=self.row["drive"]["samples"][0][2]
        ident,lead=[a[0] for a in stream["active"][:2]]
        stream["passes"]=[[ident,lead,1,1,0,0]]
        stream["pass_started"]=1
        validate_cars(stream,self.known["classes"])
        for bad in ([ident,lead,1,-1,0,0],[ident,ident,1,1,0,0],[ident,lead,3,0,3980,0]):
            stream["passes"]=[bad]
            with self.assertRaises(ValueError):
                validate_cars(stream,self.known["classes"])

    def test_lost_attempt(self):
        stream=self.row["drive"]["final"]
        stream["pass_blocked"]+=1
        with self.assertRaises(ValueError):
            validate_cars(stream,self.known["classes"])

    def test_odometer(self):
        car=self.row["drive"]["samples"][1][2]["active"][0]
        continuity(car,car,1)
        for index,change in ((3,-1),(5,3),(12,10000),(11,-1)):
            next_car=car.copy()
            next_car[index]+=change
            with self.assertRaises(ValueError):
                continuity(car,next_car,1)

    def test_goal(self):
        self.row["drive"]["samples"][0][2]["active"][0][6]=-1
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_stayed(self):
        self.row["drive"]["final"]["departures"]=0
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_priority(self):
        self.row["drive"]["final"]["yielding"]=0
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_coupling(self):
        trials=self.row["speed"]
        points=checkpoints(ref.load(ROADS)["runs"]["steam"]["wave14route"]["rows"])
        check_trials(trials,points)
        trials[1]["flow"][2][2]+=1
        with self.assertRaises(ValueError):
            check_trials(trials,points)

    def test_counter(self):
        self.row["drive"]["final"]["removed"]+=1
        with self.assertRaises(ValueError):
            validate(self.report)

    def test_tampering(self):
        self.row["summary"]["passed"]=not self.row["summary"]["passed"]
        with self.assertRaises(ValueError):
            validate(self.report)


if __name__=="__main__":
    unittest.main()
