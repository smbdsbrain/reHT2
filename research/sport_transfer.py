"""Cross-bitness loopback, two real UDP guests, reject the other data set."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path

from probe_depots import ARCHIVE, digest, ref, require
from probe_sport import RUN, party

REPORT=ref.EVIDENCE/"sport-transfer.json"


def check(report,baseline):
    builds={arch:baseline["visual_programs"][arch]["sport"] for arch in ("win32","win64")}
    rows=[dict(host=h,clients=c,edition=ed,rejected_edition=other,tick=810,rules=[1,1,15,1,1],
               agreed=3,rejected=["edition","duplicate"],contact=True)
          for h,c in (("win32","win64"),("win64","win32")) for ed,other in (("steam","gog"),("gog","steam"))]
    require(report==dict(run=RUN,builds=builds,results=rows),"wrong sport exchange")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--programs",nargs=2,type=Path,metavar=("WIN32","WIN64"))
    args=parser.parse_args()
    base=ref.load(ref.EVIDENCE/"sport-reht2.json")
    if args.programs:
        apps={ref.platform_of(p):p for p in args.programs}
        require(set(apps)=={"win32","win64"},"two Windows builds required")
        builds={name:digest(app) for name,app in apps.items()}
        for name,value in builds.items():
            require(value==base["visual_programs"][name]["sport"],"sport binary changed")

        def session(pair):
            host,guest,ed,other=pair
            result=party(apps[host],ARCHIVE/ed/"lab13/game",apps[guest],ARCHIVE/other/"lab13/game")
            return dict(host=host,clients=guest,edition=ed,rejected_edition=other,**result)

        with ThreadPoolExecutor(max_workers=4) as pool:
            rows=list(pool.map(session,[(h,c,ed,other) for h,c in (("win32","win64"),("win64","win32"))
                                        for ed,other in (("steam","gog"),("gog","steam"))]))
        data=dict(run=RUN,builds=builds,results=rows)
        check(data,base)
        REPORT.write_bytes((json.dumps(data,indent=1)+"\n").encode())
    else:
        check(ref.load(REPORT),base)
    print("4 mixed Windows sessions, 12 agreeing peers, 8 rejected entries")


if __name__=="__main__":
    main()
