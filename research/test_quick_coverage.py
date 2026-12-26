"""Check the batch evidence and exercise rejection paths without starting a game."""
import copy
import unittest
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from subprocess import CompletedProcess
from tempfile import TemporaryDirectory
from unittest.mock import patch

from quick_coverage import REPORT, REPORTS, audit, ref, signature, substitutions, grouped


class Evidence(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.base=ref.load(REPORT)
        # Reuse the read-only rows for individual report checks in this class.
        # The CLI snapshot and live-file tests below still exercise new reads.
        cls.ledger=ref.read_matrix(REPORTS)

    def test_all_reports_single_snapshot(self):
        from quick_coverage import audit_all
        with patch.object(ref,"read_matrix",wraps=ref.read_matrix) as read, \
                patch("quick_coverage.subprocess.run",side_effect=AssertionError("unexpected process")):
            self.assertEqual(audit_all(matrix=True),len(REPORTS))
            read.assert_called_once_with(REPORTS)
            self.assertEqual(len(set(REPORTS.values())),len(REPORTS))
            self.assertTrue({"travel","shortcuts","ring","stations","streak","hitch","oil",
                             "manifest","depots","wheels","devices","firm","economy","haulage","swap","encounter","law","intervention","commerce","weather","atlas","roam","journey","shift","road-fleet","continuity","waybill","handover","field","lamps","menu","soundscape","pursuit","roadside","access","video","sport","display","population","relay","tail","crossing","onboard","competition"}<=set(REPORTS.values()))

    def test_all_reports_wrong_run(self):
        from quick_coverage import audit_all
        with patch.object(ref,"load",return_value={"run":"other"}), \
                patch.object(ref,"read_matrix") as read, self.assertRaisesRegex(ValueError,"expected"):
            audit_all()
        read.assert_not_called()

    def test_all_reports_missing_rows(self):
        from quick_coverage import audit_all
        with patch.object(ref,"read_matrix",return_value={k:[] for k in REPORTS}), \
                self.assertRaisesRegex(ValueError,"travel-reht2.json"):
            audit_all(matrix=True)

    def test_matrix_rows_one_pass_preserves_duplicates(self):
        with TemporaryDirectory() as temp, patch.object(ref,"EVIDENCE",Path(temp)/"evidence"):
            path=Path(temp)/"results.tsv"
            path.write_text("run\tid\na\t1\nb\t2\na\t1\n",encoding="utf8")
            saved=ref.read_matrix(["a","c"])
            self.assertEqual(set(saved),{"a","c"})
            self.assertEqual(ref.matrix_rows("c",saved),[])
            path.write_text("run\tid\na\t3\n",encoding="utf8")
            self.assertEqual([r["id"] for r in ref.matrix_rows("a",True)],["3"])
            self.assertEqual([r["id"] for r in ref.matrix_rows("a",saved)],["1","1"])

    def test_career_groups_once(self):
        from quick_coverage import main
        with patch("sys.argv",["quick_coverage","--dev","--case","CAREER","--case","RING-17",
                               "--case","ORDER","--case","HIRE-21"]), \
                patch("atomic_build.build_tree",return_value=Path.cwd()), \
                patch("atomic_build.check_dependencies"), patch("quick_coverage.atomic") as run, \
                redirect_stdout(StringIO()):
            main()
        run.assert_called_once_with(Path.cwd(),"Release",sorted(["warehouse","freight","steering","depots",
                                    "manifest","continuity","handover","field","dispatch","race","streak","firm","economy","haulage","swap","encounter","law","intervention","pursuit","roadside","access","commerce","company","circuit","hud","market","dealer",
                                    "rival_motion","population","relay","tail","crossing","competition"]),4,True,False,False)

    def test_summary(self):
        audit(self.base)

    def test_corruption(self):
        data=copy.deepcopy(self.base)
        data["results"]["steam"]["rocks"]["hits"][1]["loss"]+=1
        with self.assertRaises(ValueError):
            audit(data)

    def test_reject(self):
        for edit in (lambda r:r["map"]["messages"].pop("X_INTEGRITY"),
                     lambda r:r["map"].update(signals=58),
                     lambda r:r["rocks"]["hits"].pop(),
                     lambda r:r["rocks"]["atlas"][4]["frames"][1].update(rock=0),
                     lambda r:r["rocks"]["hits"][0].update(integrity=10**9),
                     lambda r:r["driving"]["forks"][1].pop(),
                     lambda r:r["order"].update(reason="ORDER_EXPIRED"),
                     lambda r:r["order"].update(alert=481),
                     lambda r:r["source"].update(observed={})):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(self.base)
                edit(data["results"]["steam"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_platform(self):
        data=copy.deepcopy(self.base)
        data["programs"]["win32"]=data["programs"]["win64"]
        data["signature"]=signature(data)
        with self.assertRaises(ValueError):
            audit(data)

    def test_batch_continues_after_check(self):
        with TemporaryDirectory() as temp:
            build=Path(temp).resolve()
            (build/"quick-Release.tsv").write_text("".join(
                f"hud\t{build/'test_hud'}\t{k}\n" for k in "abcdef"),encoding="utf8")
            attempts=[]
            def run(args,**kw):
                todo=args[2:]
                attempts.append("".join(todo))
                out=b""
                for k in todo:
                    out+=f"running {k}\n".encode()
                    if k in "bd":
                        return CompletedProcess(args,1,b"",out+b"CHECK failed\n")
                return CompletedProcess(args,0,f"passed {len(todo)}\n".encode(),out)
            with patch("quick_coverage.MINIMUM",{"hud":6}),patch("quick_coverage.subprocess.run",run):
                with self.assertRaises(RuntimeError) as failure:
                    grouped(build,"Release",["hud"],1)
                self.assertEqual(attempts,["abcdef","cdef","ef"])
                self.assertIn("test_hud at b",str(failure.exception))
                self.assertIn("test_hud at d",str(failure.exception))
                self.assertEqual(str(failure.exception).count("CHECK failed"),2)

    def test_batch_stops_on_bad_trace(self):
        with TemporaryDirectory() as temp:
            build=Path(temp).resolve()
            (build/"quick-Release.tsv").write_text("".join(
                f"hud\t{build/'test_hud'}\t{k}\n" for k in "abc"),encoding="utf8")
            for code,trace in ((1,b""),(1,b"running b\n"),(1,b"running a\nrunning c\n"),
                               (0,b"running a\n"),(2,b"running a\n")):
                with patch("quick_coverage.MINIMUM",{"hud":3}),patch("quick_coverage.subprocess.run",
                        return_value=CompletedProcess([],code,b"",trace)) as run:
                    with self.assertRaises(RuntimeError):
                        grouped(build,"Release",["hud"],1)
                    self.assertEqual(run.call_count,1)

    def test_transfer_chain(self):
        import profile_transfer
        base=ref.load(REPORT.with_name("encounter-reht2.json"))
        data=ref.load(profile_transfer.REPORT)
        profile_transfer.audit(data,base)
        for key in ("sequence","from","tick","program"):
            wrong=copy.deepcopy(data)
            wrong["steam"][1][key]=None
            with self.assertRaises(ValueError):
                profile_transfer.audit(wrong,base)

    def test_law_report(self):
        original=ref.load(REPORT.with_name("law-reht2.json"))
        audit(original,matrix=self.ledger)
        for edit in (lambda s:s["constants"].__setitem__("radius",199),
                     lambda s:s["constants"]["masks"].reverse(),
                     lambda s:s["start"][2].__setitem__("spent_micro",1000),
                     lambda s:s["signals"].__setitem__(1,0),
                     lambda s:s["signals"].__setitem__(4,1295),
                     lambda s:s["series"].__setitem__(3,4),
                     lambda s:s["series"].__setitem__(-1,830000000),
                     lambda s:s["contact"].__setitem__(0,1),
                     lambda s:s["contact"].__setitem__(1,0),
                     lambda s:s["contact"].__setitem__(3,10000),
                     lambda s:s["contact"].__setitem__(5,10**9),
                     lambda s:s["contact"].__setitem__(7,0)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(original)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["law"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_weather_profile_clock(self):
        from probe_weather import clock_at
        self.assertEqual(clock_at(36000,50,1760),(0,37303))
        self.assertEqual(clock_at(36000,54,1760),(0,37213))
        self.assertEqual(clock_at(86399,0,1),(1,9))
        self.assertEqual(clock_at(0,100,2*224640),(2,0))
        with self.assertRaises(ValueError):
            clock_at(0,-1,120)

    def test_default_merge_keeps_previous_experiment(self):
        from quick_coverage import main, dispatch, REPORTS
        with TemporaryDirectory() as temp:
            path=Path(temp)/(REPORTS[dispatch.RUN]+"-reht2.json")
            prior=b'{"primary":"steam","results":{}}'
            path.write_bytes(prior)
            with patch("sys.argv",["quick_coverage","--merge","a","b","c"]), \
                    patch("quick_coverage.REPORT",path), \
                    patch("quick_coverage.merge",return_value={"run":dispatch.RUN}), \
                    self.assertRaisesRegex(ValueError,"belongs to another study"):
                main()
            self.assertEqual(path.read_bytes(),prior)

    def test_short_studies_keep_separate_outputs(self):
        import json
        from probe_handover import main
        with TemporaryDirectory() as folder:
            out=Path(folder)/"win64.json"
            original=dict(target="win64",cases=["stage_seed"],results={})
            out.write_text(json.dumps(original),"utf8")
            def collect(*args):
                return dict(original,cases=["cab_lamp"])
            argv=["probe_lamps.py","--build",folder,"--tables",folder,"--out",str(out)]
            with patch("sys.argv",argv), self.assertRaisesRegex(ValueError,"different study"):
                main("test",collect,None)
            self.assertEqual(ref.load(out),original)

    def test_roadside_report(self):
        from probe_roadside import RUN
        original=ref.load(REPORT.with_name("roadside-reht2.json"))
        audit(original,matrix=self.ledger)
        for ed in ("steam","gog"):
            sections=original["results"][ed]["roadside"]
            for key in sections:
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["roadside"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
            for key in sections["source"]:
                with self.subTest(edition=ed,reference=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["roadside"]["source"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
        data=copy.deepcopy(original)
        data["results"]["steam"]["roadside"]["source"]["routes"][0][-1]+=2500
        data["signature"]=signature(data)
        with self.assertRaisesRegex(ValueError,"route cost"):
            audit(data)
        rows={RUN:copy.deepcopy(self.ledger[RUN])}
        rows[RUN].pop()
        with self.assertRaisesRegex(ValueError,"stale roadside"):
            audit(original,matrix=rows)

    def test_video_transfer(self):
        from video_transfer import REPORT as transfer, check
        baseline = ref.load(REPORT.with_name("video-reht2.json"))
        source = ref.load(transfer)
        check(source, baseline)
        for key in ("file", "state", "count", "end", "contact", "program"):
            with self.subTest(field=key):
                damaged = copy.deepcopy(source)
                damaged["readers"]["linux64"]["films"]["steam"]["win32"][key] = "0"*64
                with self.assertRaises(ValueError):
                    check(damaged, baseline)

    def test_competition_selection(self):
        from quick_coverage import main
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            with patch("sys.argv",["quick_coverage","--build",str(build),"--case","DEAL-19",
                                   "--case","HIRE-16","--case","FLOW-08"]), \
                    patch("quick_coverage.atomic",return_value=205) as run:
                main()
            run.assert_called_once_with(build,"Release",["competition"],4,False,False,False)

    def test_competition_reports(self):
        from probe_competition import check
        summary=ref.load(REPORT.with_name("competition-reht2.json"))
        audit(summary,matrix=self.ledger)
        for ed in ("steam","gog"):
            for change in (lambda x:x["bid"].update(bids=0),
                           lambda x:x["automatic"].update(at=3599),
                           lambda x:x["plan"].update(wins=0),
                           lambda x:x["lead"].__setitem__(2,0),
                           lambda x:x["balance"].__setitem__(1,x["balance"][0]),
                           lambda x:x["rows"][-2].__setitem__(11,1),
                           lambda x:x["rows"][-1].__setitem__(3,1),
                           lambda x:x["rows"][1].__setitem__(1,803)):
                data=copy.deepcopy(summary)
                scene=data["results"][ed]["competition"]
                change(scene)
                with self.assertRaises(ValueError):
                    check(scene)
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_onboard_selection(self):
        from quick_coverage import main
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            with patch("sys.argv",["quick_coverage","--build",str(build),"--case","DETAIL-01",
                                   "--case","SERVICE-08","--case","DETAIL-06"]), \
                    patch("quick_coverage.atomic",return_value=385) as run:
                main()
            run.assert_called_once_with(build,"Release",["onboard","wheels"],4,False,False,False)

    def test_onboard_controls(self):
        main=ref.load(REPORT.with_name("onboard-reht2.json"))
        for label in ("journey","crossing"):
            with self.subTest(control=label):
                batch=ref.load(REPORT.with_name(f"onboard-{label}.json"))
                audit(batch)
                self.assertEqual(main["visual_programs"],batch["visual_programs"])
                self.assertEqual(set(main["results"]),set(batch["results"]))
                for row in batch["results"].values():
                    self.assertEqual(row[label]["physics"],"onboard")

    def test_onboard_reports(self):
        from probe_onboard import check
        summary=ref.load(REPORT.with_name("onboard-reht2.json"))
        audit(summary,matrix=self.ledger)
        for ed in ("steam","gog"):
            for key in ("tests","attached","transmission","source","journal","normal","alternate","start"):
                data=copy.deepcopy(summary)
                data["results"][ed]["onboard"][key]=None
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)
            for change in (lambda x:x["tests"][0].update(peak=31),
                           lambda x:x["start"]["rows"][7].__setitem__(1,"0.00"),
                           lambda x:x["alternate"].update(speed=0)):
                values=copy.deepcopy(summary["results"][ed]["onboard"])
                change(values)
                with self.assertRaises(ValueError):
                    check(values,ed)

    def test_crossing_reports(self):
        summary=ref.load(REPORT.with_name("crossing-reht2.json"))
        audit(summary,matrix=self.ledger)
        for ed in ("steam","gog"):
            for key in ("map","stock","lines","diary"):
                data=copy.deepcopy(summary)
                data["results"][ed]["crossing"][key]=None
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)
            for i,key in enumerate(("integrity","m","rank","police","tick","cash","score")):
                data=copy.deepcopy(summary)
                data["results"][ed]["crossing"]["runs"][i][key]+=1
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_tail_reports(self):
        from population_transfer import report,verify
        summary=ref.load(REPORT.with_name("tail-reht2.json"))
        audit(summary,matrix=self.ledger)
        proof=ref.load(report(summary))
        verify(proof,summary)
        for ed in ("steam","gog"):
            for key in ("rows","links","ev","stock","trucks","tech"):
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(summary)
                    data["results"][ed]["tail"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
            for gate in ("0803","0103","0003"):
                for step,key in ((0,"hits"),(0,"last"),(1,"position"),(1,"moves")):
                    with self.subTest(edition=ed,gate=gate,step=step,section=key):
                        data=copy.deepcopy(summary)
                        data["results"][ed]["tail"]["visits"][gate][step][key]=None
                        data["signature"]=signature(data)
                        with self.assertRaises(ValueError):
                            audit(data)
            for field in ("records","ticks"):
                data=copy.deepcopy(proof)
                if field=="ticks":
                    data[field][0]-=1
                else:
                    data[field][ed][-1]="0"*64
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    verify(data,summary)

    def test_relay_reports(self):
        from population_transfer import report,verify
        summary=ref.load(REPORT.with_name("relay-reht2.json"))
        audit(summary,matrix=self.ledger)
        proof=ref.load(report(summary))
        verify(proof,summary)
        for ed in ("steam","gog"):
            for key in summary["results"][ed]["relay"]:
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(summary)
                    data["results"][ed]["relay"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
            data=copy.deepcopy(proof)
            data["records"][ed].pop()
            data["signature"]=signature(data)
            with self.assertRaises(ValueError):
                verify(data,summary)
        for key in ("ticket","due","rate"):
            data=copy.deepcopy(summary)
            data["results"]["steam"]["relay"]["transfers"][2][{"ticket":8,"due":9,"rate":10}[key]]+=1
            data["signature"]=signature(data)
            with self.assertRaises(ValueError):
                audit(data)

    def test_population_transfer(self):
        from population_transfer import REPORT as transfer,verify
        summary=ref.load(REPORT.with_name("population-reht2.json"))
        original=ref.load(transfer)
        verify(original,summary)
        for key in ("producer","source","ticks","programs"):
            data=copy.deepcopy(original)
            data[key]=None
            data["signature"]=signature(data)
            with self.assertRaises(ValueError):
                verify(data,summary)
        data=copy.deepcopy(original)
        data["records"]["steam"].pop()
        data["signature"]=signature(data)
        with self.assertRaises(ValueError):
            verify(data,summary)

    def test_population_pixels(self):
        from population_pixels import REPORT as frames,check
        original=ref.load(frames)
        check(original)
        for key in ("inside","outside","variants"):
            data=copy.deepcopy(original)
            data["targets"]["win64"]["results"]["steam"][key][0]=2000
            with self.assertRaises(ValueError):
                check(data)

    def test_population_report(self):
        original=ref.load(REPORT.with_name("population-reht2.json"))
        audit(original,matrix=self.ledger)
        for ed in ("steam","gog"):
            for key in original["results"][ed]["population"]:
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["population"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)

    def test_display_pixels(self):
        from display_pixels import REPORT as frames,check
        original=ref.load(frames)
        check(original)
        for key in original["targets"]["win32"]["results"]["steam"]:
            with self.subTest(key=key):
                data=copy.deepcopy(original)
                data["targets"]["win32"]["results"]["steam"][key]=1 if key=="outside" else 0
                with self.assertRaises(ValueError):
                    check(data)

    def test_display_report(self):
        original=ref.load(REPORT.with_name("display-reht2.json"))
        audit(original,matrix=self.ledger)
        for ed in ("steam","gog"):
            for key in original["results"][ed]["display"]:
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["display"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
            for preset,field in (("low","textures"),("sides","rear_meshes"),("off","surfaces"),
                                 ("far","ground"),("sides","particles"),("far","reflections")):
                data=copy.deepcopy(original)
                data["results"][ed]["display"]["valley"][preset][field]=None
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_sport_pixels(self):
        from sport_pixels import REPORT as frames,check
        original=ref.load(frames)
        check(original)
        for key in ("colours","text","panel"):
            data=copy.deepcopy(original)
            data["targets"]["win32"]["results"]["steam"]["ball"][key]=[0]*5 if key=="panel" else 0
            with self.assertRaises(ValueError):
                check(data)

    def test_sport_exchange(self):
        from sport_transfer import REPORT as transfer,check
        original=ref.load(REPORT.with_name("sport-reht2.json"))
        data=ref.load(transfer)
        check(data,original)
        for row in data["results"]:
            row["contact"]=False
            with self.assertRaises(ValueError):
                check(data,original)
            row["contact"]=True

    def test_sport_report(self):
        from probe_sport import RUN
        original=ref.load(REPORT.with_name("sport-reht2.json"))
        audit(original,matrix=self.ledger)
        for ed in ("steam","gog"):
            for key in original["results"][ed]["sport"]:
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["sport"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
            for section,key in (("source","thresholds"),("arenas","trial"),("arenas","awards"),
                                ("network","agreed"),("network","contact"),("network","rejected")):
                data=copy.deepcopy(original)
                del data["results"][ed]["sport"][section][key]
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)
        rows={RUN:copy.deepcopy(self.ledger[RUN])}
        rows[RUN][0]["mode"]="sim"
        with self.assertRaisesRegex(ValueError,"stale sport"):
            audit(original,matrix=rows)

    def test_video_report(self):
        from probe_video import RUN
        original=ref.load(REPORT.with_name("video-reht2.json"))
        audit(original,matrix=self.ledger)
        for ed in ("steam","gog"):
            sections=original["results"][ed]["video"]
            for key in sections:
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["video"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
            for key in sections["source"]:
                with self.subTest(edition=ed,reference=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["video"]["source"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
        rows={RUN:copy.deepcopy(self.ledger[RUN])}
        rows[RUN].pop()
        with self.assertRaisesRegex(ValueError,"stale video"):
            audit(original,matrix=rows)

    def test_access_report(self):
        from probe_access import RUN
        original=ref.load(REPORT.with_name("access-reht2.json"))
        audit(original,matrix=self.ledger)
        for ed in ("steam","gog"):
            sections=original["results"][ed]["access"]
            for key in sections:
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["access"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
            for key in sections["source"]:
                with self.subTest(edition=ed,reference=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["access"]["source"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
        rows={RUN:copy.deepcopy(self.ledger[RUN])}
        rows[RUN].pop()
        with self.assertRaisesRegex(ValueError,"stale access"):
            audit(original,matrix=rows)

    def test_pursuit_report(self):
        from probe_pursuit import RUN
        original=ref.load(REPORT.with_name("pursuit-reht2.json"))
        audit(original,matrix=self.ledger)
        for ed in ("steam","gog"):
            sections=original["results"][ed]["pursuit"]
            for key in sections:
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["pursuit"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
            for key in sections["source"]:
                with self.subTest(edition=ed,reference=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["pursuit"]["source"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
        rows={RUN:copy.deepcopy(self.ledger[RUN])}
        rows[RUN].pop()
        with self.assertRaisesRegex(ValueError,"stale pursuit"):
            audit(original,matrix=rows)

    def test_soundscape_report(self):
        from probe_soundscape import RUN
        original=ref.load(REPORT.with_name("soundscape-reht2.json"))
        audit(original,matrix=self.ledger)
        for ed in ("steam","gog"):
            for key in original["results"][ed]["soundscape"]:
                with self.subTest(edition=ed,section=key):
                    data=copy.deepcopy(original)
                    data["results"][ed]["soundscape"][key]=None
                    data["signature"]=signature(data)
                    with self.assertRaises(ValueError):
                        audit(data)
        rows={RUN:copy.deepcopy(self.ledger[RUN])}
        rows[RUN].pop()
        with self.assertRaisesRegex(ValueError,"stale sound"):
            audit(original,matrix=rows)

    def test_menu_report(self):
        original=ref.load(REPORT.with_name("menu-reht2.json"))
        audit(original,matrix=self.ledger)
        for key in original["results"]["steam"]["menu"]:
            with self.subTest(section=key):
                data=copy.deepcopy(original)
                data["results"]["steam"]["menu"][key]=None
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_menu_matrix(self):
        from probe_menu import RUN
        original=ref.load(REPORT.with_name("menu-reht2.json"))
        rows={RUN:copy.deepcopy(self.ledger[RUN])}
        rows[RUN].pop()
        with self.assertRaisesRegex(ValueError,"stale menu"):
            audit(original,matrix=rows)

    def test_lamps_report(self):
        from probe_lamps import merge
        original=ref.load(REPORT.with_name("lamps-reht2.json"))
        audit(original,matrix=self.ledger)
        for key in original["results"]["steam"]["rigs"]["depot"]:
            with self.subTest(section=key):
                data=copy.deepcopy(original)
                data["results"]["steam"]["rigs"]["depot"][key]=None
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)
        rows=[dict(target=k,binaries=v,cases=original["cases"],results=copy.deepcopy(original["results"]))
              for k,v in original["programs"].items()]
        self.assertEqual(merge(rows),original)
        rows[0]["results"]["steam"]["rigs"]["platform"]["changes"][-1][0]+=1
        with self.assertRaises(ValueError):
            merge(rows)

    def test_field_report(self):
        from probe_field import merge
        original=ref.load(REPORT.with_name("field-reht2.json"))
        audit(original,matrix=self.ledger)
        for key in original["results"]["steam"]["field"]:
            with self.subTest(section=key):
                data=copy.deepcopy(original)
                data["results"]["steam"]["field"][key]=None
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)
        rows=[dict(target=k,binaries=v,cases=original["cases"],results=copy.deepcopy(original["results"]))
              for k,v in original["programs"].items()]
        self.assertEqual(merge(rows),original)
        with self.assertRaises(ValueError):
            merge([rows[0],rows[0],rows[2]])
        rows[2]["results"]["gog"]["field"]["start"][1][-1]=0
        with self.assertRaises(ValueError):
            merge(rows)

    def test_handover_report(self):
        original=ref.load(REPORT.with_name("handover-reht2.json"))
        audit(original,matrix=self.ledger)
        for key in original["results"]["steam"]:
            with self.subTest(section=key):
                data=copy.deepcopy(original)
                data["results"]["steam"][key]=None
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_handover_targets(self):
        from probe_handover import merge
        original=ref.load(REPORT.with_name("handover-reht2.json"))
        rows=[dict(target=k,binaries=v,cases=original["cases"],results=copy.deepcopy(original["results"]))
              for k,v in original["programs"].items()]
        self.assertEqual(merge(rows),original)
        with self.assertRaises(ValueError):
            merge([rows[0],rows[0],rows[1]])
        rows[1]["results"]["gog"]["road"][0]+=1
        with self.assertRaises(ValueError):
            merge(rows)

    def test_waybill_report(self):
        original=ref.load(REPORT.with_name("waybill-reht2.json"))
        audit(original,matrix=self.ledger)
        for key in ("counts","legs","pairs","boundary","archived","estimate","digest","reference"):
            with self.subTest(section=key):
                data=copy.deepcopy(original)
                data["results"]["steam"][key]=0
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_continuity_report(self):
        original=ref.load(REPORT.with_name("continuity-reht2.json"))
        audit(original,matrix=self.ledger)
        for group,key in (("debt","end"),("storm","kept"),("storm","ticket"),("storm","wear"),
                          ("guard","preserved"),("detour","marks"),("detour","hits"),
                          ("reserved","node"),("pickup","local"),("hire","gate"),("hire","ticket"),
                          ("hire","travel"),("hire","loaded"),("hire","price"),("trade","cash")):
            with self.subTest(section=group,key=key):
                data=copy.deepcopy(original)
                data["results"]["steam"]["continuity"][group][key]=-1
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_continuity_exchange(self):
        from probe_continuity import check_exchange,merge_exchange
        data=ref.load(REPORT.with_name("continuity-reht2.json"))
        transferred=ref.load(REPORT.with_name("continuity-exchange.json"))
        rows=[]
        for ed,files in transferred["editions"].items():
            scene=data["results"][ed]["continuity"]
            for target,programs in data["visual_programs"].items():
                rows.append(dict(game=scene["game"],supply=scene["supply"],program=programs["trip"],
                                 files=copy.deepcopy(files),create=target=="win64"))
        self.assertEqual(merge_exchange(data,rows[::-1]),transferred)
        for group in (rows[:-1],rows[:-1]+[rows[0]]):
            with self.assertRaises(ValueError):
                merge_exchange(data,group)
        rows[0]["files"]["hire"][2]="0"*64
        with self.assertRaises(ValueError):
            merge_exchange(data,rows)
        for key in ("road","hire","race"):
            changed=copy.deepcopy(transferred)
            changed["editions"]["steam"][key][0]+=1
            changed["signature"]=signature(changed)
            with self.assertRaises(ValueError):
                check_exchange(data,changed)

    def test_dispatch_report(self):
        original=ref.load(REPORT.with_name("road-fleet-reht2.json"))
        audit(original,matrix=self.ledger)
        for group,key in (("debt","end"),("retry","cash"),("retry","tickets"),("sale","fee"),
                          ("sale","node"),("sale","slot"),("pair","ticks"),("pair","road"),
                          ("pair","metres"),("pair","licences"),("staff","ticket"),("staff","paid"),
                          ("staff","simultaneous"),("staff","debit"),("staff","cash_cents")):
            with self.subTest(section=group,key=key):
                data=copy.deepcopy(original)
                data["results"]["steam"]["dispatch"][group][key]=0
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_shift_report(self):
        original=ref.load(REPORT.with_name("shift-reht2.json"))
        audit(original,matrix=self.ledger)
        for edit in (lambda s:s["rescue"].update(calls=2),
                     lambda s:s["observations"][0].reverse(),
                     lambda s:s["density"].reverse(),
                     lambda s:s["traffic"].update(through=7217),
                     lambda s:s["traffic"].update(cash=0),
                     lambda s:s["traffic"].update(peak=3),
                     lambda s:s["services"].update(gps=0),
                     lambda s:s["services"].update(remaining=800),
                     lambda s:s["day"]["ticks"].reverse(),
                     lambda s:s["day"]["income"].reverse(),
                     lambda s:s["day"].update(rooms=94),
                     lambda s:s["day"].update(cash_cents=4000000),
                     lambda s:s["profile"].update(credit=100),
                     lambda s:s["profile"].update(name="Oleg")):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(original)
                edit(data["results"]["steam"]["shift"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_journey_report(self):
        original=ref.load(REPORT.with_name("journey-reht2.json"))
        audit(original,matrix=self.ledger)
        for edit in (lambda s:s["reference"].update(kg=1700),
                     lambda s:s["restart"].update(deadline=208607),
                     lambda s:s["restart"].update(near=0),
                     lambda s:s["wall"].update(intact_ppm=1000000),
                     lambda s:s["wall"]["dents"].reverse(),
                     lambda s:s["starts"].update(pairs=439),
                     lambda s:s["starts"]["shift_mm"].pop("701"),
                     lambda s:s["mountain"].update(rooms=140),
                     lambda s:s["lane"].update(credit=0),
                     lambda s:s["race"].update(place=1),
                     lambda s:s["race"]["slots"].reverse(),
                     lambda s:s["race"].update(credit=3056999057),
                     lambda s:s["solo"].update(mounts=4),
                     lambda s:s["solo"].update(rooms=45),
                     lambda s:s["solo"].update(tick=40206),
                     lambda s:s["cancel"].update(balance=40000000000)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(original)
                edit(data["results"]["steam"]["journey"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_roam_report(self):
        original=ref.load(REPORT.with_name("roam-reht2.json"))
        audit(original,matrix=self.ledger)
        for edit in (lambda s:s["survey"]["totals"].update(portals=0),
                     lambda s:s["survey"]["open_ends"].pop(),
                     lambda s:s["survey"]["gaps"].popitem(),
                     lambda s:s["survey"].update(positions="0"*64),
                     lambda s:s["cli"]["bridge"]["rooms"].pop(),
                     lambda s:s["cli"]["bridge_back"].update(contacts=3),
                     lambda s:s["cli"]["tunnel_back"].update(weather=[2,0,1000000]),
                     lambda s:s["cli"]["wall"].update(body=1604),
                     lambda s:s["cli"]["station"].update(arrived=0),
                     lambda s:s["cli"]["fall"].update(hits=0),
                     lambda s:s["cli"]["reopen"].update(faces=1034)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(original)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["roam"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_roam_survey_version(self):
        import probe_roam as roam
        report=ref.load(REPORT.with_name("roam-reht2.json"))
        for ed in ("steam","gog"):
            data=report["results"][ed]["roam"]
            legacy=roam.checksum(report["fleet_programs"])==roam.WAY_PROGRAMS
            roam.check_result(data,legacy=legacy)
            with self.assertRaisesRegex(ValueError,"geometry"):
                roam.check_result(data,legacy=not legacy)

    def test_roam_contact_diff(self):
        import probe_roam as roam
        self.assertEqual(len(roam.segment_index()),2259)
        old={"a":[1,2,4],"c":[0,0,0]}
        new={"a":[2,1,4],"b":[0,0,0]}
        delta=list(roam.changes(old,new))
        self.assertEqual([(k,g,l) for k,_,_,g,l in delta],[("a",2,2),("b",0,9),("c",9,0)])
        self.assertEqual(list(roam.changes(new,new)),[])
        for broken in ([],["S 0"],["R room_a","R room_a"],
                       ["R room_ag_022","S "+"0 "*13+"8"]):
            with self.assertRaises(ValueError):
                roam.extract_gaps(broken)

    def test_roam_namespace(self):
        import probe_roam as roam
        from collections import Counter
        self.assertEqual(len(set(roam.CASES)),len(roam.CASES))
        self.assertEqual(Counter(k.split(".")[0] for k in roam.inventory_cases()),
                         {"NODE":704,"MAP3":2058,"ROOM":941,"SEG":2259})
        self.assertFalse(any(".MENV." in k for k in roam.CASES))

    def test_visual_report(self):
        original=ref.load(REPORT.with_name("atlas-reht2.json"))
        audit(original,matrix=self.ledger)
        for edit in (lambda s:s.update(assets="0"*64),
                     lambda s:s.update(materials="1"*64),
                     lambda s:s["stats"].update(direct=5457),
                     lambda s:s["drives"][21].__setitem__(2,0),
                     lambda s:s["drives"][21].__setitem__(7,0),
                     lambda s:s["models"].pop("menv/dr"),
                     lambda s:s["models"]["env/cf"].__setitem__(2,0),
                     lambda s:s["cli"]["trip"][4].update(wheels=4),
                     lambda s:s["cli"]["trailer"].__setitem__(5,0)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(original)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["atlas"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_visual_namespace(self):
        import probe_visual as visual
        from collections import Counter
        self.assertEqual(len(set(visual.CASES)),len(visual.CASES))
        self.assertEqual(Counter(k.split(".")[0] for k in visual.inventory_cases()),
                         dict(MAT=5457,PACK=152,TRUCK=43,CAB=28,MAP3=1085,TECH=43))
        self.assertEqual(len(visual.NET),311)
        self.assertIn(("menv/dr","room_dr_099"),visual.EMPTY)
        self.assertNotIn(("env/dr","room_dr_099"),visual.EMPTY)

    def test_weather_report(self):
        original=ref.load(REPORT.with_name("weather-reht2.json"))
        audit(original,matrix=self.ledger)
        for edit in (lambda s:s["settings"].__setitem__(1,49),
                     lambda s:s["constants"].__setitem__(5,.04),
                     lambda s:s["sky"].__setitem__(0,95),
                     lambda s:s["sounds"]["rain"].__setitem__(2,50318),
                     lambda s:s["flow"]["mix"].__setitem__(2,11),
                     lambda s:s["flow"]["traction"][2].__setitem__(4,8905),
                     lambda s:s["flow"]["asphalt"][1].__setitem__(4,9292),
                     lambda s:s["flow"]["split"][1].__setitem__(6,0)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(original)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["weather"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_commerce_report(self):
        original=ref.load(REPORT.with_name("commerce-reht2.json"))
        audit(original,matrix=self.ledger)
        for edit in (lambda s:s["constants"].__setitem__("threshold",.3),
                     lambda s:s["counts"].__setitem__(5,7),
                     lambda s:s["parts"].reverse(),
                     lambda s:s.__setitem__("stock","0"*64),
                     lambda s:s["flow"]["ledger"].__setitem__(1,200000000000),
                     lambda s:s["flow"]["prices"].__setitem__(0,22000000000),
                     lambda s:s["flow"]["saves"].pop(),
                     lambda s:s["flow"]["before"].__setitem__(0,0),
                     lambda s:s["flow"]["after"].__setitem__(0,22000),
                     lambda s:s["flow"].__setitem__("node",50),
                     lambda s:s["flow"]["retail"].__setitem__(1,0),
                     lambda s:s["stop"].__setitem__(0,0),
                     lambda s:s["stop"].__setitem__(4,0),
                     lambda s:s["stop"].__setitem__(7,0),
                     lambda s:s["stop"].__setitem__(10,0)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(original)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["commerce"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_intervention_report(self):
        original=ref.load(REPORT.with_name("intervention-reht2.json"))
        audit(original,matrix=self.ledger)
        for edit in (lambda s:s["constants"]["fees"].reverse(),
                     lambda s:s["constants"].__setitem__("car",.7),
                     lambda s:s["factors"].__setitem__(2,13),
                     lambda s:s["goods"].__setitem__(3,1),
                     lambda s:s["stop"].__setitem__(1,17600),
                     lambda s:s["stop"].__setitem__(4,0),
                     lambda s:s["demand"]["panel"].__setitem__("demand_micro",0),
                     lambda s:s["agreement"]["road"].__setitem__("accepted",2),
                     lambda s:s["agreement"]["road"].__setitem__("cheated",1),
                     lambda s:s["agreement"]["panel"].__setitem__("truce_until",7201),
                     lambda s:s["agreement"]["cash"].__setitem__(2,14000000000),
                     lambda s:s["agreement"]["cash"].__setitem__(-1,0)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(original)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["intervention"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_combined_external_groups(self):
        from quick_coverage import main
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            batches=build/"summaries"
            reports={name:ref.load(REPORT.with_name(name+"-reht2.json")) for name in ("law","depots")}
            count=sum(data["atomic"] for data in reports.values())
            exe=build/"delivery"
            exe.touch()
            index=build/"quick-Release.tsv"
            index.write_text("".join(f"{label}\t{label}\t{case}\n" for label,r in reports.items()
                                     for case in r["cases"]),encoding="utf-8")
            def scenes(program,tables,root,ed,groups,accept):
                self.assertEqual(groups,["depots","law"])
                self.assertTrue(accept)
                return {k:r["results"][ed][k] for k,r in reports.items()}
            flags=["quick_coverage","--build",temp,"--tables",temp,"--both","--with-atomic","--compile",
                   "--out-dir",str(batches),"--case","LAW-03","--case","DEPOTS","--case","LAW-04"]
            with patch("sys.argv",flags), patch("quick_coverage.atomic",return_value=count) as run, \
                    patch("atomic_build.delivery_program",return_value=exe), \
                    patch("quick_coverage.scenes",side_effect=scenes) as play, \
                    patch("quick_coverage.ref.platform_of",return_value="win64"), \
                    patch("quick_coverage.digest",return_value="digest"):
                main()
                run.assert_called_once_with(build,"Release",["depots","law"],4,True,True,with_atomic=True)
                self.assertEqual(play.call_count,2)
                for key,prior in reports.items():
                    data=ref.load(batches/f"{key}-win64.json")
                    for field in ("cases","results","atomic"):
                        self.assertEqual(data[field],prior[field])
                run.return_value=count+1
                with self.assertRaisesRegex(ValueError,"wrong number"):
                    main()
                run.return_value=count
                s=index.read_text(encoding="utf-8")
                index.write_text(s.replace("law\tlaw\tfault.wrong\n","law\tlaw\tfault.back\n"),encoding="utf-8")
                with self.assertRaisesRegex(ValueError,"incomplete batch"):
                    main()

    def test_encounter_report(self):
        original=ref.load(REPORT.with_name("encounter-reht2.json"))
        audit(original,matrix=self.ledger)
        for edit in (lambda s:s["physical"].__setitem__(2,0),
                     lambda s:s["physical"].__setitem__(5,1000),
                     lambda s:s["frames"][1]["contact"].__setitem__("count",2),
                     lambda s:s["frames"][3]["staff"].__setitem__(7,10**9),
                     lambda s:s["frames"][2]["owner"].__setitem__(0,64),
                     lambda s:s["frames"][2].__setitem__("credit",0),
                     lambda s:s["pay"].__setitem__(1,0),
                     lambda s:s["pins"].pop(),
                     lambda s:s["slots"]["quick"].__setitem__(1,0),
                     lambda s:s["slots"]["exits"].__setitem__(0,"menu"),
                     lambda s:s["same"].__setitem__(0,False)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(original)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["encounter"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_swap_report(self):
        base=ref.load(REPORT.with_name("swap-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s["rule"].__setitem__(2,0),
                     lambda s:s["fleet"].pop(),
                     lambda s:s["fleet"][16].__setitem__(1,64),
                     lambda s:s["frames"][0]["player"].__setitem__(11,75),
                     lambda s:s["frames"][1]["employee"].__setitem__(0,72),
                     lambda s:s["frames"][2]["player"].__setitem__(6,0),
                     lambda s:s["frames"][3]["money"].__setitem__(0,0),
                     lambda s:s["frames"][4]["employee"].__setitem__(15,0),
                     lambda s:s["frames"][5]["body"].__setitem__(1,0),
                     lambda s:s["frames"][5]["market"].__setitem__(3,1),
                     lambda s:s["same"].__setitem__(1,False)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["swap"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_haulage_report(self):
        base=ref.load(REPORT.with_name("haulage-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s.update(stock="0"*64),
                     lambda s:s["sources"]["ai02"]["orders"][1].__setitem__(7,10),
                     lambda s:s["sources"]["ai02"]["orders"][0].__setitem__(16,9),
                     lambda s:s["sources"]["wave14route"]["orders"][-1].__setitem__(17,123),
                     lambda s:s["sources"]["wave14route"]["orders"][-1].__setitem__(19,0),
                     lambda s:s["sources"]["ai02"]["charges"][41].__setitem__(3,14000000),
                     lambda s:s["routes"].pop(),
                     lambda s:s["routes"][0].__setitem__(5,1),
                     lambda s:s["routes"][33].__setitem__(7,0),
                     lambda s:s["local"][0].__setitem__(2,0),
                     lambda s:s["local"][1].__setitem__(5,1),
                     lambda s:s["career"][0].__setitem__(5,1),
                     lambda s:s["career"][1].__setitem__(2,0),
                     lambda s:s["career"][2].__setitem__(8,101),
                     lambda s:s["career"][5].__setitem__(18,2),
                     lambda s:s["career"][6].__setitem__(19,0),
                     lambda s:s["career"][7].__setitem__(3,0),
                     lambda s:s["career"][8].__setitem__(11,75),
                     lambda s:s["same"].__setitem__(0,False),
                     lambda s:s["same"].__setitem__(1,False)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["haulage"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_economy_report(self):
        base=ref.load(REPORT.with_name("economy-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s["limits"].update(delay=7),
                     lambda s:s["limits"].update(interval=29.5),
                     lambda s:s["archives"]["wave14route"].update(parked=0),
                     lambda s:s["archives"]["ai02"]["far"][0].__setitem__(2,0),
                     lambda s:s["archives"]["ai02"]["near"].clear(),
                     lambda s:s["rates"][4].__setitem__(2,0),
                     lambda s:s["draws"][1].__setitem__(1,0),
                     lambda s:s["ride"].__setitem__(5,0),
                     lambda s:s["work"].__setitem__(2,329902200),
                     lambda s:s["work"].__setitem__(4,0),
                     lambda s:s["work"].__setitem__(7,0),
                     lambda s:s["cli"]["payroll"][1].__setitem__(3,10000000),
                     lambda s:s["cli"]["ai"][1].__setitem__(0,176401),
                     lambda s:s["cli"]["ai"][-1].__setitem__(7,1),
                     lambda s:s["cli"]["debt"][1].__setitem__(3,1),
                     lambda s:s["cli"]["debt"][4].__setitem__(4,0),
                     lambda s:s["cli"]["debt"][-1].__setitem__(4,12),
                     lambda s:s["cli"]["saves"].update(hired="0"*64)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["economy"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_firm_report(self):
        base=ref.load(REPORT.with_name("firm-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s["limits"].update(threshold=.5),
                     lambda s:s["limits"].update(release_flag=2),
                     lambda s:s["records"]["ai02"]["counts"][0].__setitem__(1,7),
                     lambda s:s["records"]["wave14route"]["counts"].pop(),
                     lambda s:s["people"][13].__setitem__(0,1),
                     lambda s:s["people"][0].__setitem__(3,8000001),
                     lambda s:s["people"][1].__setitem__(5,0),
                     lambda s:s["career"][31].__setitem__(7,0),
                     lambda s:s["career"][32].__setitem__(7,1),
                     lambda s:s["career"][-1].__setitem__(4,0),
                     lambda s:s.update(selection="0"*64),
                     lambda s:s["session"]["moves"].__setitem__(1,0),
                     lambda s:s["session"]["grid"][0].__setitem__(0,2),
                     lambda s:s["session"]["staff"][0].update(remaining_mm=0),
                     lambda s:s["session"]["snapshots"].pop()):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["firm"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_streak_report(self):
        base=ref.load(REPORT.with_name("streak-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s["limits"].update(flag=2),
                     lambda s:s["limits"].update(offset=544),
                     lambda s:s["limits"].update(cap=2),
                     lambda s:s["fleet"]["grants"].__setitem__(7,3),
                     lambda s:s["fleet"]["drivers"][2].__setitem__(1,92),
                     lambda s:s["fleet"]["drivers"][1].__setitem__(5,0),
                     lambda s:s["fleet"]["career"][7].__setitem__(4,13),
                     lambda s:s["fleet"]["career"][8].__setitem__(1,9),
                     lambda s:s["fleet"]["career"][9].__setitem__(5,3),
                     lambda s:s["fleet"]["career"][0].__setitem__(11,2),
                     lambda s:s["fleet"].update(shared=0),
                     lambda s:s["dry"]["grid"].pop(),
                     lambda s:s["oil"].update(field=4),
                     lambda s:s["dry"].update(journal=s["oil"]["journal"])):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["streak"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_tanker_report(self):
        base=ref.load(REPORT.with_name("oil-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s["limits"].__setitem__(0,1000000),
                     lambda s:s["archive"].update(different=99),
                     lambda s:s["fleet"]["routes"].pop(),
                     lambda s:s["fleet"].update(receipts=672),
                     lambda s:s["depot"]["signs"].__setitem__(1,17),
                     lambda s:s["depot"].update(premium=1),
                     lambda s:s["pickup"].update(deadline=99860),
                     lambda s:s["pickup"]["save"].__setitem__(0,363),
                     lambda s:s["impact"]["fire"].pop(),
                     lambda s:s["impact"]["events"].pop(),
                     lambda s:s["impact"].update(integrity=1000000000)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["oil"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_hitch_report(self):
        base=ref.load(REPORT.with_name("hitch-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s["limits"].__setitem__(2,310000),
                     lambda s:s["fleet"].update(listed=485),
                     lambda s:s["fleet"]["excluded"].pop(),
                     lambda s:s["fleet"].update(steps=4439),
                     lambda s:s["depot"]["lamps"].__setitem__(2,1),
                     lambda s:s["pickup"].update(deadline=49147),
                     lambda s:s["storm"]["masses"].__setitem__(2,16000),
                     lambda s:s["platform"].update(bend_urad=0),
                     lambda s:s["pickup"]["saves"].pop(),
                     lambda s:s["pickup"]["events"].pop()):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["hitch"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_manifest_report(self):
        base=ref.load(REPORT.with_name("manifest-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s["fleet"]["local"].pop(),
                     lambda s:s["fleet"].update(pairs=227),
                     lambda s:s["fleet"].update(both_orders=228),
                     lambda s:s["loss"].update(course="0800"),
                     lambda s:s["solo"]["gauges"].__setitem__(2,850),
                     lambda s:s["race"]["receipts"][0].update(amount_micro=0),
                     lambda s:s["loss"]["events"].pop(),
                     lambda s:s["loss"].update(saved=482),
                     lambda s:s["solo"].update(journal=s["race"]["journal"])):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["manifest"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_depot_report(self):
        base=ref.load(REPORT.with_name("depots-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s["time"]["hits"].pop("PAIR.01.02"),
                     lambda s:s["time"]["errors"].update({"PAIR.00.02":0}),
                     lambda s:s["geometry"]["outside"].pop(),
                     lambda s:s["freight"].update(lane=105),
                     lambda s:s["routes"].update(extended=0),
                     lambda s:s["revisions"].pop(),
                     lambda s:s["dispatch"].update(cancel=26)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["depots"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_depot_supply_only_imports_membership(self):
        from probe_depots import supply
        with TemporaryDirectory() as temp:
            path=Path(temp)/"goods"
            path.write_bytes(b"fixture")
            def export(rows):
                return supply([("sample",[(0,rows,[])])],path)[0]
            a=export({(1,0):(10,2,900,450),(3,0):(6,5,600,200),(1101,0):(35,25,100,800)})
            b=export({(4,0):(6,8,1,1),(3,0):(10,3,111,900),(1,0):(6,4,0,20)})
            self.assertEqual(a,b)
            self.assertNotEqual(a,export({(101,0):(6,5,600,200),(1,0):(10,2,900,450)}))
            path.write_bytes(b"different")
            self.assertNotEqual(b,export({(4,0):(6,8,1,1),(3,0):(10,3,111,900)}))

    def test_depot_no_transition_between_series(self):
        from probe_depots import history,PAIRS
        costs={}
        offers={}
        for pair in PAIRS:
            _,a,b=pair.split(".")
            gate=100*int(a)+1
            costs[gate,int(b)]=(500000,600000)
            offers[gate,int(b)]=(1,int(b),0,60000)
        first=(1,offers,[])
        late=(2,offers,[])
        second=(3,{k:(2,v[1],50,60001) for k,v in offers.items()},[])
        r=history([("one",[first,late]),("two",[second])],costs)
        self.assertEqual(r["counts"],dict(saves=3,stable=110,late=110))
        self.assertEqual(r["errors"],{})
        costs[1,2]=(500000,599999)
        s=history([("one",[first]),("two",[second])],costs)
        self.assertEqual(s["errors"],{"PAIR.00.02":1})

    def test_ctest_index(self):
        import json
        from quick_coverage import check_index
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            program=str(build/"test_radio")
            index=build/"quick-Release.tsv"
            index.write_text(f"radio\t{program}\tcall\n",encoding="utf8")
            def output(*names):
                return json.dumps(dict(tests=[dict(name=n,command=[program,n],
                        properties=[dict(name="LABELS",value=["atomic","radio","batch_radio"])])
                        for n in names])).encode()
            with patch("quick_coverage.MINIMUM",{"radio":1}), patch("quick_coverage.subprocess.check_output") as show:
                show.return_value=output("call")
                check_index(build,"Release")
                for group in (("offer",),("call","offer"),("call","call"),()):
                    show.return_value=output(*group)
                    with self.assertRaises(ValueError):
                        check_index(build,"Release")

    def test_dev_native_selection(self):
        from quick_coverage import main
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            with patch("atomic_build.build_tree",return_value=build), \
                    patch("atomic_build.check_dependencies") as check, \
                    patch("quick_coverage.atomic",return_value=104) as run:
                with patch("sys.argv",["quick_coverage","--dev","--case","HITCH","--case","RIG.26.39",
                                       "--case","ORDER-21","--case","LINK.095.147"]):
                    main()
                run.assert_called_once_with(build,"Release",["hitch"],4,True,False,False)
                check.assert_called_once_with(build)
                with patch("sys.argv",["quick_coverage","--dev"]):
                    main()
                self.assertIn("hitch",run.call_args.args[2])
                self.assertIn("oil",run.call_args.args[2])
                self.assertIn("streak",run.call_args.args[2])
                self.assertIn("race",run.call_args.args[2])

    def test_probe_layout(self):
        from atomic_build import delivery_program
        from quick_coverage import FLEET_PROBES
        with TemporaryDirectory() as temp, patch("atomic_build.os") as system:
            system.name="nt"
            build=Path(temp)
            (build/"Release").mkdir()
            (build/"tests").mkdir()
            program=build/"Release"/"reht2_delivery.exe"
            program.touch()
            self.assertEqual(delivery_program(build,"Release"),program)
            (build/"build.ninja").touch()
            self.assertEqual(delivery_program(build,"Release"),build/program.name)
            for name,probe in FLEET_PROBES.items():
                with self.subTest(probe=name):
                    file="test_"+name+".exe"
                    self.assertEqual(probe.fleet_program(program),build/"tests"/"Release"/file)
                    self.assertEqual(probe.fleet_program(build/program.name),build/"tests"/file)
                    self.assertEqual(probe.fleet_program(build/"reht2_delivery"),build/"tests"/("test_"+name))

    def test_dev_no_evidence(self):
        from contextlib import redirect_stderr
        from quick_coverage import main
        with redirect_stderr(StringIO()), patch("atomic_build.build_tree") as configure:
            for flags in (["--out","dummy"],["--both"],["--tables","dummy"],["--config","Debug"]):
                with patch("sys.argv",["quick_coverage","--dev",*flags]), self.assertRaises(SystemExit) as ex:
                    main()
                self.assertEqual(ex.exception.code,2)
            configure.assert_not_called()

    def test_dev_header_dependencies(self):
        from atomic_build import check_dependencies
        with TemporaryDirectory() as temp:
            build=Path(temp)
            obj=build/"CMakeFiles/reht2_base.dir/src/base/reader.cpp.obj"
            obj.parent.mkdir(parents=True)
            obj.touch()
            tool=build/"configured Ninja.exe"
            tool.touch()
            cache=build/"CMakeCache.txt"
            cache.write_text(f"CMAKE_MAKE_PROGRAM:FILEPATH={tool}\n",encoding="utf-8")
            with patch("atomic_build.os.name","nt"), patch("atomic_build.subprocess.check_output") as graph:
                graph.return_value=b"#deps 0"
                with self.assertRaises(RuntimeError):
                    check_dependencies(build)
                graph.return_value=b"..\\..\\include\\reht2\\base\\reader.hpp"
                check_dependencies(build)
                self.assertEqual(graph.call_args.args[0][0],str(tool))
                cache.write_text("CMAKE_MAKE_PROGRAM:FILEPATH=missing\n",encoding="utf-8")
                with self.assertRaisesRegex(RuntimeError,"selected by CMake"):
                    check_dependencies(build)
                self.assertEqual(graph.call_count,2)

    def test_compile_refreshes_only_missing_group(self):
        from quick_coverage import atomic
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp)
            (build/"CMakeCache.txt").touch()
            index=build/"quick-Release.tsv"
            index.write_text("hud\tp\ta\n",encoding="utf8")
            with patch("quick_coverage.subprocess.run") as launch, patch("quick_coverage.grouped",return_value=1), \
                    patch("quick_coverage.MINIMUM",{"depots":1}):
                atomic(build,"Release",["depots"],1,True,True)
                self.assertEqual([call.args[0][1] for call in launch.call_args_list],["-S","--build"])
                self.assertEqual(launch.call_args.args[0][-1],"quick_depots_data")
                launch.reset_mock()
                index.write_text("depots\tp\ta\n",encoding="utf8")
                atomic(build,"Release",["depots"],1,True,False)
                launch.assert_called_once()
                self.assertEqual(launch.call_args.args[0][-1],"test_depots")

    def test_wheel_report(self):
        base=ref.load(REPORT.with_name("wheels-reht2.json"))
        audit(base,matrix=self.ledger)
        for edit in (lambda s:s["fleet"].update(mounts=101),
                     lambda s:s["fleet"].update(supports=204),
                     lambda s:s["turns"].pop(),
                     lambda s:s["asphalt"][2].__setitem__(3,1)):
            with self.subTest(line=edit.__code__.co_firstlineno):
                data=copy.deepcopy(base)
                for ed in ("steam","gog"):
                    edit(data["results"][ed]["wheels"])
                data["signature"]=signature(data)
                with self.assertRaises(ValueError):
                    audit(data)

    def test_selection_inside_atomic(self):
        from quick_coverage import atomic
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            def native(args,**kw):
                if args[0]=="cmake":
                    self.assertEqual(args[-2:],["--target","quick_atomic_data"])
                    return CompletedProcess(args,0)
                self.assertEqual(args[1:],["--batch","a"])
                return CompletedProcess(args,0,b"passed 1\n",b"running a\n")
            with patch("quick_coverage.MINIMUM",{"hud":1,"radar":1}), \
                    patch("quick_coverage.subprocess.run",side_effect=native) as run:
                with self.assertRaisesRegex(ValueError,"native CMake index"):
                    atomic(build,"Release",["hud"],1,False,True,with_atomic=True)
                index=build/"quick-Release.tsv"
                index.write_text("".join(f"{g}\t{build/('test_'+g)}\ta\n" for g in ("hud","radar")),encoding="utf8")
                self.assertEqual(atomic(build,"Release",["hud"],4,True,True,with_atomic=True),1)
                self.assertEqual(run.call_count,3)
                self.assertCountEqual([c.args[0][0].name for c in run.call_args_list[1:]],["test_hud","test_radar"])
                with self.assertRaises(ValueError):
                    atomic(build,"Release",["hud"],1,False,True,True,with_atomic=True)

    def test_selection_overlap(self):
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            index=build/"quick-Release.tsv"
            index.write_text(f"company\t{build/'test_company'}\tflow.map\n"
                             f"travel\t{build/'test_company'}\tflow.map\n"
                             f"travel\t{build/'test_travel'}\taway\n",encoding="utf8")
            def native(args,**kw):
                self.assertEqual(len(args),3)
                return CompletedProcess(args,0,b"passed 1\n",f"running {args[-1]}\n".encode())
            with patch("quick_coverage.MINIMUM",{"travel":2,"company":1}), \
                    patch("quick_coverage.subprocess.run",side_effect=native) as run:
                self.assertEqual(grouped(build,"Release",["company","travel"],1,["travel"]),2)
                self.assertEqual(run.call_count,2)
                self.assertEqual(grouped(build,"Release",["company","travel"],1,["company"]),1)
                self.assertEqual(run.call_count,4)

    def test_visual_one_build(self):
        from quick_coverage import atomic, LABELS
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            groups=LABELS["VISUAL"].split("|")
            self.assertEqual(set(groups),{"display","menu","video","atlas","roam","journey","weather","access",
                                          "sport","population"})
            self.assertEqual(len(groups),len(set(groups)))
            with patch("quick_coverage.grouped",return_value=1913), patch("quick_coverage.subprocess.run") as run:
                atomic(build,"Release",groups,4,True,False)
                run.assert_called_once()
                self.assertEqual(run.call_args.args[0][-len(groups):],["test_"+name for name in sorted(groups)])

    def test_career_one_build(self):
        from quick_coverage import atomic, LABELS
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            groups=LABELS["CAREER"].split("|")
            with patch("quick_coverage.grouped",return_value=888), patch("quick_coverage.subprocess.run") as run:
                atomic(build,"Release",groups,4,True,False)
                run.assert_called_once()
                self.assertEqual(run.call_args.args[0][-2:],["--target","quick_career"])

    def test_multiple_failures(self):
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            (build/"quick-Release.tsv").write_text("".join(f"{g}\t{build/('test_'+g)}\t{g}\n"
                                                 for g in ("hud","radar")),encoding="utf8")
            def native(args,**kw):
                return CompletedProcess(args,1,b"",f"running {args[-1]}\n".encode())
            with patch("quick_coverage.MINIMUM",{"hud":1,"radar":1}), patch("quick_coverage.subprocess.run",native):
                for jobs in (1,4):
                    with self.assertRaises(RuntimeError) as failure:
                        grouped(build,"Release",["hud","radar"],jobs)
                    self.assertIn("test_hud at hud",str(failure.exception))
                    self.assertIn("test_radar at radar",str(failure.exception))

    def test_grouped_workers(self):
        with TemporaryDirectory() as temp, redirect_stdout(StringIO()):
            build=Path(temp).resolve()
            index=build/"quick-Release.tsv"
            index.write_text("".join(f"{g}\t{build/('test_'+g)}\ta\n" for g in ("hud","radar")),encoding="utf8")
            def native(args,**kw):
                output=b"running a\n" if args[0].stem!="test_radar" or ok else b"running b\n"
                return CompletedProcess(args,0,b"passed 1\n",output)
            with patch("quick_coverage.MINIMUM",{"hud":1,"radar":1}), patch("quick_coverage.subprocess.run",native):
                for jobs in (1,4):
                    ok=True
                    self.assertEqual(grouped(build,"Release",["hud","radar"],jobs),2)
                    ok=False
                    with self.assertRaises(RuntimeError):
                        grouped(build,"Release",["hud","radar"],jobs)

    def test_substitute(self):
        cases=[("A","%s"),("B","%g%%"),("C","%d"),("D","ok")]
        self.assertEqual(list(substitutions(cases)),[
            ("A","sIvan","Ivan"),("B","g42.5","42.5%"),("C","d3","3"),("D","-","ok")])


if __name__=="__main__":
    unittest.main()
