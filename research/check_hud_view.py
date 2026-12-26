"""Headless Chromium smoke test of the offline replay, using only synthetic inputs."""
import argparse
import html
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from ref_inputs import require
from report_template import race_template


def fixture():
    begin,tail=race_template()
    order=dict(place=2,field=3,maximum_micro=3000000,estimate_micro=2000000,
               integrity_ppb=1000000000,kg=170,m3=8.5,mass_permille=170,volume_permille=850)
    frames=[]
    for tick in (0,1,600,1200):
        active=0<tick<1200
        frames.append(dict(tick=tick,pose=[tick/10,0,0],progress_mm=tick*100,
                           speed=11 if tick==600 else 0,unit="km/h",rpm100=2,gear="N",
                           order=order if active else None,licence_time=None,licences=0,
                           time="00:08" if active else "00:00",cash_micro=10000000,
                           service=dict(litres_ml=76500,capacity_ml=255000,warning=False,blink=False,
                                        fuel_ppm=300000,tyres_ppm=985000,brakes_ppm=1000000),
                           f3=dict(cash=100,vehicle=57),vehicle_price=22000,rivals=[[13,4],None]))
    frames[1].update(parking_brake=True,hitch=1)
    frames[2].update(parking_brake=True,hitch=2)
    frames[1]["weather"]=dict(second=5*3600+7*60,rain_ppm=900000,lights=2,wiping=1)
    frames[1]["nearby"]=dict(action="collect",node=262,variant=64,price_micro=9900000000)
    frames[1]["street"]=dict(demand_micro=3200000000)
    frames[2]["street"]=dict(truce_until=7800)
    trip=dict(tick=1200,hz=120,status="paid",place=2,transaction_micro=2000000,
              points=[[0,0,0],[120,0,120000]],roads=[[0,0,120,0],[20,5,100,5],[0,1,1,1]],
              panel=dict(bounds_mm=[[0,-30000,0],[120000,30000,0]],places=[],
                         hidden=[1,2],reveals=[[600,1,[1]]],
                         frames=[dict(tick=0,signals=0,current=None,target=None),
                                 dict(tick=600,signals=1,target="0200",cut_mm=[130000,[80000,5000,0],[100000,5000,0]],
                                      current=[1,600,"DESTINATION","DESTINATION 0200",0])]),
              from_="0100",to="0200",
              cargo="SAMPLE",hud_track=frames,events=[[0,"offered"],[1,"loaded"],[240,"rescue"],[1200,"paid"]],
              road_calls=[dict(tick=240,paid_micro=1153000009)],
              cb=[dict(tick=600,spent_micro=1000000)])
    trip["from"]=trip.pop("from_")
    return begin+json.dumps(trip)+tail


# Count strokes of the cached background, including the two route layers.
COUNT="""<script>
window.backStrokes=0;
const stroke=CanvasRenderingContext2D.prototype.stroke;
CanvasRenderingContext2D.prototype.stroke=function(...args){
 if(!this.canvas.isConnected && args[0] instanceof Path2D)window.backStrokes++;
 return stroke.apply(this,args);
};
</script>"""

PROBE="""
<script>
(()=>{
 const by=id=>document.getElementById(id);
 function check(ok){if(!ok)throw new Error('test failed')}
 check(by('rank').textContent==='2 / 3'&&by('gear').textContent==='N');
 check(document.body.scrollWidth<=innerWidth);
 let seek=by('seek');
 check(window.backStrokes===3);
 window.backStrokes=0;
 seek.value=240;seek.dispatchEvent(new Event('input'));
 check(by('phase').textContent.includes('Требуют'));
 check(!by('parkingLamp').hidden&&!by('lamps').hidden);
 check(!by('couplingLamp').hidden&&!by('couplingLamp').classList.contains('loose'));
 check(document.body.scrollWidth<=innerWidth);
 check(!by('skyClock').hidden && by('skyTime').textContent==='05:07');
 check(by('skyInfo').textContent==='Дождь · Дальний · Дворники');
 check(!by('counter').hidden && by('action').textContent==='Забрать заказ');
 check(by('offerPrice').textContent.replaceAll(String.fromCharCode(160),'').includes('9900,00'));
 check(by('event').textContent.includes('911')&&by('fuel').textContent.includes("76,5"));
 check(!by('service').hidden&&by('fuelBar').style.width==='30%'&&by('tyres').textContent.includes('99'));
 seek.value=600;seek.dispatchEvent(new Event('input'));
 check(by('phase').textContent==='Мир 60 с');
 check(!by('parkingLamp').hidden&&by('couplingLamp').classList.contains('loose'));
 check(by('couplingLamp').textContent.includes('отцеплен'));
 check(by('skyClock').hidden);
 check(by('counter').hidden);
 check(by('speed').textContent==='11'&&by('event').textContent.includes('1,00'));
 check(window.backStrokes===4 && by('message').textContent.includes('0200'));
 window.backStrokes=0;
 seek.value=240;seek.dispatchEvent(new Event('input'));
 check(window.backStrokes===3 && by('message').hidden);
 seek.value=600;seek.dispatchEvent(new Event('input'));
 by('follow').click();
 check(by('follow').textContent==='Весь путь');
 by('play').click();check(by('play').textContent==='Пауза');
 by('play').click();check(by('play').textContent==='Пуск');
 document.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight'}));
 check(by('rank').textContent==='2-е'&&by('time').textContent==='00:00');
 check(by('lamps').hidden&&by('parkingLamp').hidden&&by('couplingLamp').hidden);
 check(by('play').textContent==='Сначала'&&by('volumeBar').style.width==='0%');
 const c=by('map');
 check(c.width>200&&c.height>200&&c.getContext('2d').getImageData(c.width/2,c.height/2,1,1).data[3]);
 document.documentElement.dataset.result='passed';
})();
</script>
"""


def test(browser):
    with TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        # A local srcdoc keeps the test frame and parent in the same origin.
        content=html.escape(COUNT+fixture().replace("</body>",PROBE+"</body>"),quote=True)
        page=Path(tmp)/"index.html"
        for width in (390,800,1280):
            page.write_text(f"""<!doctype html><iframe width="{width}" height="1240"
              srcdoc="{content}" onload="this.contentDocument.documentElement.dataset.result==='passed'
              &&document.body.setAttribute('data-hud','ok')"></iframe>""","utf8")
            result=subprocess.run([browser,"--headless=new","--no-first-run","--disable-sync",
                                   "--no-default-browser-check","--disable-background-networking",
                                   "--disable-gpu","--user-data-dir="+str(Path(tmp)/"profile"),
                                   "--virtual-time-budget=1250","--dump-dom",page.as_uri()],
                                  capture_output=True,timeout=45)
            require(not result.returncode and b'<body data-hud="ok">' in result.stdout,
                    f"failed dashboard at width {width}")
            print(width,"ok")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--browser",type=Path,required=True)
    test(parser.parse_args().browser.resolve())
