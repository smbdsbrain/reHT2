"""Policy for the dry, loaded simulator ZIL. Measurements are in SI units."""
import math
from ref_inputs import require

# Mean absolute error, nearest-rank 95th percentile, largest single error.
LIMITS = {"direct": (.25,.65,1.), "rolling": (.15,.40,.65),
          "lateral": (.35,.90,2.), "heading": (.04,.10,.30)}
HUD_DELAY = 1.15


def score(errors, name):
    values = sorted(abs(x) for x in errors)
    require(values and all(math.isfinite(x) for x in values), "empty or nonfinite "+name)
    n = len(values)
    observed = (math.fsum(values)/n, values[math.ceil(.95*n)-1], values[-1])
    return dict(n=n, mae=round(observed[0],6), p95=round(observed[1],6), maximum=round(observed[2],6),
                limits=list(LIMITS[name]), accepted=all(a<=b for a,b in zip(observed,LIMITS[name])))


def stopping_errors(data, prediction):
    trials, pairs = data["trials"], prediction["predicted"]
    require(len(trials)==len(pairs) and len(trials)>=24,"missing brake trials")
    direct = [rest-down-(t["rest_m"]-t["down_m"]) for t,(down,rest) in zip(trials,pairs)]
    result = {"direct":score(direct,"direct")}
    coast = []
    for group in ("coast","rolling"):
        if group not in data:
            continue
        measured = data[group]
        estimates = prediction[group]["predicted"]
        require(len(measured)==len(estimates) and len(measured)==15,"missing coast trials")
        coast.extend(p-t["brake_m"] for t,p in zip(measured,estimates))
    if coast:
        result["rolling"]=score(coast,"rolling")
    return result


def route_check(r):
    turns = r["steering"]
    require(turns["profile"]=="steering-v1" and sum(turns[k] for k in ("left","right","centre"))==r["tick"],
            "missing steering ticks")
    require(min(turns[k] for k in ("left","right","centre"))>0 and
            abs(turns["odometer_mm"]-r["length_mm"])<=r["length_mm"]*.02,
            "station and travel are inconsistent")
    rows = r["trajectory"]
    require(len(rows)>=2 and len(r["xyz"])==3 and all(len(row)==9 and all(map(math.isfinite,row))
            for row in rows) and math.dist(rows[-1][2:5],r["xyz"])<=1e-5,"missing or inconsistent cab pose")
    require(rows[0][0]==1 and rows[-1][0]==r["tick"] and rows[0][1]==0 and
            rows[-1][1]==r["progress_mm"] and r["tick"]<=r["deadline_tick"], "incomplete trace")
    peak=0
    for a,b in zip(rows,rows[1:]):
        dt = (b[0]-a[0])/120
        require(0<dt<=.1, "trace gap")
        step = math.dist(a[2:4],b[2:4])
        # Projection may skip the inside corner of a polyline. Physical XY
        # must still agree with speed, allowing for rotation about the rear.
        require(step<=(max(a[7],b[7])+2.5)*dt+.02 and abs(b[1]-a[1])<8000,
                "discontinuous drive")
        peak=max(step,peak)
    zone = r["warehouse"]
    require(zone["store"]==900 and zone["key"] and zone["axis"]==[1,0] and
            zone["centre"]==[2377.5,-545,210] and zone["extent"]==[7.5,5,2], "wrong warehouse")
    require(all(abs(a-b)<=d for a,b,d in zip(r["xyz"],zone["centre"],zone["extent"])),
            "paid outside receiving area")
    return dict(samples=len(rows), longest_step_mm=round(peak*1000), xyz_mm=[round(v*1000) for v in r["xyz"]],
                controls=turns, warehouse=zone)
