#pragma once

// Inline, offline view of the same dashboard samples sent to a headless client.
// Only the local report contains the player's road graph.
constexpr auto race_report_begin=u8R"RHT(<!doctype html>
<html lang="ru"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>reHT2 · Повтор рейса</title>
<style>
*{box-sizing:border-box}
:root{color-scheme:dark;--ink:#f4f3ea;--soft:#aab8bc;--gold:#ffbf54;--aqua:#6ae1c2;--line:#38454d;--panel:#1a242c}
body{margin:0;background:#10171d;color:var(--ink);font:15px system-ui,Arial,sans-serif;font-variant-numeric:tabular-nums}
main{width:min(1420px,94%);margin:0 auto 30px}
header,.status,.head,.amount,.keys,.legend,footer,.mini{display:flex;align-items:center;gap:14px}
header{height:74px}header b{font-size:23px;letter-spacing:-1px}header b span{color:var(--gold)}
h1{font-size:16px;font-weight:550;margin:0;border-left:1px solid var(--line);padding-left:16px}
#route{margin-left:auto;font-weight:650;font-size:16px}
label,button,select{font:inherit}button,select{cursor:pointer;border:1px solid #576772;background:#222f38;color:var(--ink);border-radius:7px;padding:8px 13px;font-weight:550}
button:hover,select:hover{border-color:var(--gold)}button:focus-visible,select:focus-visible,input:focus-visible{outline:2px solid var(--aqua);outline-offset:3px}
#play{background:var(--gold);color:#182024;min-width:110px;border:0;padding:10px 12px}
#play:hover{background:#ffcf77}
.sub,small,footer,.legend{color:var(--soft)}small{font-size:12px;letter-spacing:.04em}
.status{background:var(--panel);display:grid;grid-template-columns:1.28fr 1fr 1fr 1fr 1fr 1fr;gap:0;border-radius:12px 12px 0 0;padding:18px 0;border-bottom:1px solid var(--line)}
.status>div{padding:0 20px;min-width:0}.status>div+div{border-left:1px solid var(--line)}
.status b{display:block;font:600 clamp(21px,2.4vw,36px)/1.2 ui-monospace,Consolas,monospace;margin-top:3px}
#speed{color:var(--gold)}#time{color:var(--aqua)}
#unit{font-size:15px;color:var(--soft)}.grid{display:grid;grid-template-columns:minmax(0,1fr) 308px}
.map{position:relative;min-height:425px;background:#131e26;overflow:hidden}
canvas{position:absolute;width:100%;height:100%;inset:0}
#follow{position:absolute;top:16px;right:16px;background:#16232dec;font-size:13px}
#modes{display:flex;align-items:center;gap:8px;flex-wrap:wrap;background:#10171d;padding:10px 16px}
#modes button,#modes select{padding:7px 10px;font-size:13px}
#message{font-size:13px;color:var(--gold);overflow-wrap:anywhere;white-space:pre-line}
#pager:disabled{opacity:.55}
#location{position:absolute;top:23px;left:20px;font-size:14px;text-shadow:0 1px 5px #000}
.legend{position:absolute;bottom:14px;left:17px;font-size:12px;border-radius:5px;padding:7px 11px;background:#10171ddd}
.legend span:before{display:inline-block;content:"";vertical-align:1px;width:8px;height:8px;border-radius:50%;background:var(--aqua);margin-right:6px}
.legend span:first-child:before{background:var(--gold)}
aside{background:var(--panel);border-left:1px solid var(--line);padding:21px 23px}
.head,.amount,.mini{justify-content:space-between}
.head{font-weight:600;font-size:17px}.badge{color:var(--aqua);font-size:12px;font-weight:600}
#cargo{font:600 16px ui-monospace,Consolas,monospace;margin:18px 0 4px;overflow-wrap:anywhere}
.amount{margin-top:16px;font-size:14px}.amount b{font-weight:600;white-space:nowrap}
.mini{font-size:12px;color:var(--soft);margin-top:6px}
.bar{margin-top:8px;border-radius:3px;height:6px;background:#0d1419}
.bar i{display:block;width:0;height:100%;border-radius:inherit;background:var(--aqua)}
#estimateBar{background:var(--gold)}
.wallet{border-top:1px solid var(--line);margin-top:20px}
#wallet{font-size:19px;color:var(--gold)}
.bottom{padding:12px 20px 17px;border-radius:0 0 12px 12px;background:var(--panel);border-top:1px solid var(--line)}
input[type=range]{accent-color:var(--gold);width:100%;margin:1px 0 10px;cursor:pointer}
.keys{flex-wrap:wrap;gap:10px}#elapsed{font:15px ui-monospace,Consolas,monospace}
#event{margin-left:auto;text-align:right;font-size:14px}
footer{justify-content:space-between;margin-top:13px;font-size:12px;flex-wrap:wrap}
@media(max-width:940px){.status>div{padding:0 12px}.status small{font-size:11px}.grid{grid-template-columns:minmax(0,1fr) 270px}aside{padding:18px}#event{width:100%;text-align:left}}
@media(max-width:740px){main{width:96%}header{height:55px;gap:8px}header b{font-size:20px}h1{padding-left:9px;font-size:14px}#route{font-size:13px}
.status{grid-template-columns:1fr 1fr 1fr;row-gap:12px;padding:12px 0}.status>div:nth-child(4){border:none}
.grid{display:flex;flex-direction:column}.map{min-height:350px}.bottom{padding:12px}.keys{gap:7px}aside{border-left:0;border-top:1px solid var(--line)}
#location{left:10px;top:16px;font-size:12px}#follow{right:10px;top:8px;padding:7px 9px}#event{font-size:13px}
#play{min-width:90px}#elapsed{font-size:13px}select{font-size:14px;padding:8px}.status b{font-size:20px}.legend{left:8px;bottom:8px}}
#lamps{display:flex;gap:8px;align-items:center;flex-wrap:wrap;font-size:13px;font-weight:650;background:var(--panel)}
#lamps:not([hidden]){padding:10px 20px;border-bottom:1px solid var(--line)}
#lamps[hidden]{display:none}
#lamps span{padding:4px 10px;border-radius:6px;border:1px solid currentColor}
#parkingLamp{color:#ff998b}#couplingLamp{color:var(--aqua)}#couplingLamp.loose{color:var(--gold)}
</style></head>
<body><main>
<header><b><span>re</span>HT2</b><h1>Повтор рейса</h1><span id="route"></span></header>
<section class="status" aria-label="Приборы">
<div><small>Скорость</small><b><span id="speed"></span> <span id="unit"></span></b></div>
<div><small>АКПП</small><b id="gear"></b></div><div><small>×100 об/мин</small><b id="rpm"></b></div>
<div><small>Место</small><b id="rank"></b></div><div><small>Осталось</small><b id="time"></b></div>
<div><small>Лицензии</small><b id="permits"></b></div>
</section>
<div id="lamps" aria-label="Сигналы кабины" hidden>
<span id="parkingLamp" hidden>B · Стояночный тормоз</span>
<span id="couplingLamp" hidden></span>
</div>
<div id="modes">
<button id="mode">Карта региона</button>
<select aria-label="Объекты карты" id="places"><option value="-1">Все метки</option><option value="0">АЗС</option><option value="1">СТО</option><option value="2">Стоянки</option><option value="3">Города</option><option value="6">Склады</option><option value="7">Нефтебазы</option></select>
<button id="pager">Пейджер · P</button>
<button id="cue" aria-pressed="false">Звук выкл.</button><span id="message" aria-live="polite"></span>
</div>
<div class="grid">
<section class="map"><canvas id="map" aria-label="Положение машины и участников на карте"></canvas>
<span id="location"></span><button id="follow">К машине</button>
<div class="legend"><span>Игрок</span><span>Соперники</span></div></section>
<aside aria-label="Данные заказа и загрузки">
<div class="head">Заказ <span class="badge" id="phase"></span></div>
<div id="cargo"></div><small id="target"></small>
<div class="amount"><span id="earn">Прогноз</span><b id="estimate"></b></div>
<div class="bar"><i id="estimateBar"></i></div><div class="mini"><span>Максимум</span><span id="maximum"></span></div>
<div class="amount">Сохранность<b id="health"></b></div>
<div class="bar"><i id="healthBar"></i></div>
<div class="amount">Масса<b id="mass"></b></div>
<div class="bar"><i id="massBar"></i></div>
<div class="amount">Объём<b id="volume"></b></div>
<div class="bar"><i id="volumeBar"></i></div>
<div id="service" hidden><div class="amount">Топливо<b id="fuel"></b></div>
<div class="bar"><i id="fuelBar"></i></div>
<div class="mini"><span id="tyres"></span><span id="brakes"></span></div></div>
<div class="wallet"><div class="amount">На счету<b id="wallet"></b></div>
<div class="mini" id="skyClock" hidden><span id="skyTime"></span><b id="skyInfo"></b></div>
<div class="mini" id="counter" hidden><span id="action"></span><b id="offerPrice"></b></div>
<div id="capital" hidden><div class="bar" style="position:relative"><i id="cashBar"></i><i id="vehicleBar" style="position:absolute;right:0;top:0;background:var(--gold)"></i></div>
<div class="mini">Машина<span id="investment"></span></div></div><div class="mini">Срок лицензии<span id="expiry"></span></div></div>
</aside>
</div>
<section class="bottom">
<input id="seek" type="range" min="0" value="0" step="1" aria-label="Такт рейса">
<div class="keys"><button id="play">Пуск</button>
<select id="rate" aria-label="Скорость повтора"><option>1</option><option>4</option><option selected>16</option><option>64</option></select>
<span id="elapsed"></span><span id="event"></span></div>
</section>
<footer><span>Пробел — пуск и пауза · ← → — 5 секунд · Shift + ← → — один такт</span><span id="tick"></span></footer>
</main><script id="trip" type="application/json">)RHT";

constexpr auto race_report_end=u8R"RHT(</script><script>
(()=>{
"use strict";
const $=id=>document.getElementById(id),set=(id,value)=>$(id).textContent=value;
const trip=JSON.parse($("trip").textContent),frames=trip.hud_track,points=trip.points;
const canvas=$("map"),g=canvas.getContext("2d"),seek=$("seek");
const money=value=>new Intl.NumberFormat("ru-RU",{minimumFractionDigits:2,maximumFractionDigits:2}).format(value/1e6)+" $";
const number=(n,k=2)=>n.toFixed(k).replace(".",",");
const bar=(id,x)=>$(id+"Bar").style.width=Math.max(0,Math.min(x*100,100))+"%";
const clock=t=>[Math.floor(t/trip.hz/60),Math.floor(t/trip.hz)%60].map(x=>String(x).padStart(2,"0")).join(":");
const last=trip.tick,contract=frames.find(f=>f.order)?.order;
set("route",trip.from+" → "+trip.to);set("cargo",trip.cargo);set("target","Склад назначения "+trip.to);
set("maximum",contract ? money(contract.maximum_micro) : "—");
const payments=[];
let spent=0;
for(const call of trip.cb||[]){
 if(call.spent_micro>spent){payments.push([call.tick,money(call.spent_micro-spent)]);spent=call.spent_micro}
}
seek.max=last;
for(const o of $("rate").options){o.value=o.textContent;o.textContent+="×"}
let tick=0,playing=false,previous=0,follow=false,request=0;
let left=Infinity,top=-Infinity,right=-Infinity,bottom=Infinity;
for(const [x,y] of points){left=Math.min(left,x);right=Math.max(right,x);bottom=Math.min(bottom,y);top=Math.max(top,y)}
const roads=trip.roads.map(a=>{
 const path=new Path2D();path.moveTo(a[0],a[1]);
 for(let i=2;i<a.length;i+=2)path.lineTo(a[i],a[i+1]);
 return path;
});
const route=new Path2D();
points.forEach(([x,y],i)=>i ? route.lineTo(x,y) : route.moveTo(x,y));
const extent=points[points.length-1][2],back=document.createElement("canvas");
const panel=trip.panel,views=panel.frames;
const appear=roads.map(()=>0);
for(const i of panel.hidden)appear[i]=Infinity;
for(const [at,,links] of panel.reveals)for(const i of links)appear[i]=at;
let entry=views[0],browse=null,detail=0;
const labels=["АЗС","СТО","Стоянка","Город","Номер АЗС","Склад","Склад","Нефтебаза"];
const tint=["#5ad6bd","#ff9f79","#90aeff","#f5f5ee","#5ad6bd","#f8cf78","#f8cf78","#b894f4"];
function page(){
 const recent=new Map();
 for(const frame of views){
   if(frame.tick>tick)break;
   if(frame.current)recent.set(frame.current[0],frame.current);
 }
 const messages=[...recent.values()].sort((a,b)=>b[0]-a[0]).slice(0,8);
 if(!messages.length)return;
 const pos=browse ? messages.findIndex(x=>x[0]===browse[0])+1 : 0;
 browse=messages[pos%messages.length];render();
}
let audio=null,signal=0;
$("cue").onclick=()=>{
 if(!window.AudioContext){$("cue").disabled=true;return}
 if(audio){audio.close();audio=null}
 else{audio=new AudioContext();audio.resume()}
 $("cue").setAttribute("aria-pressed",String(Boolean(audio)));
 set("cue",audio?"Звук вкл.":"Звук выкл.");
};
function ring(){
 const data=audio.createBuffer(1,2400,24000),wave=data.getChannelData(0);
 for(let i=0;i<2400;++i)wave[i]=(Math.abs(i%24-12)-6)*Math.min(i,2400-i,120)/1966;
 const voice=audio.createBufferSource();voice.buffer=data;voice.connect(audio.destination);voice.start();
}
function updatePanel(){
 let lo=0,hi=views.length;
 while(hi-lo>1){let i=(lo+hi)>>1;if(views[i].tick<=tick)lo=i;else hi=i}
 entry=views[lo];
 if(playing && audio && entry.signals>signal)ring();
 signal=entry.signals;
 if(browse && browse[1]>tick)browse=null;
 const alert=browse||entry.current;
 const names={ROCKFALL:"Обвал",ROAD_WORKS:"Дорожные работы",FLOOD:"Подтопление",ROAD_OPEN:"Проезд открыт",
 DESTINATION:"Доставка на склад",FINE_SPEEDING:"Штраф за скорость",YOU_MADE:"Выплата",SERVICE_PAID:"Помощь на дороге",
 X_INTEGRITY:"Сохранность груза",LICENCES_EXPIRED:"Истекло лицензий"};
 const line=alert ? alert[3] : "";
 const label=alert && names[alert[2]];
 const description=label && line.startsWith(alert[2]+" ") ? label+" "+line.slice(alert[2].length+1).replace(/\.000000$/,"").replace(/^OBST_([A-Z]+)_(\d+)$/,"· $1-$2") : line;
 if(panel.worker && tick>=last){
   set("location","Рейс сотрудника № "+panel.worker.driver+" · "+clock(panel.worker.track.at(-1)?.[0]||0));
 }
 set("message",alert ? clock(alert[1])+" · "+description : "Нет новых сообщений");
 $("message").hidden=!alert;
 $("pager").disabled=!views.some(v=>v.tick<=tick && v.current);
}
function changeView(){
 detail=(detail+1)%3; follow=false;
 set("follow","К машине");
 set("mode",["Карта региона","Крупнее","Скрыть метки"][detail]);
 render();
}
$("mode").onclick=changeView;
$("pager").onclick=page;
$("places").onchange=()=>{if(!detail)changeView();else render()};
let cached="";
)RHT"
u8R"RHT(function draw(f){
 const rect=canvas.getBoundingClientRect(),w=rect.width,h=rect.height,r=Math.min(devicePixelRatio||1,2);
 const size=[Math.round(w*r),Math.round(h*r)];
 if(!size[0]||!size[1])return;
 if(canvas.width!==size[0]||canvas.height!==size[1]){canvas.width=size[0];canvas.height=size[1];cached=""}
 const [x,y,yaw]=f.pose;
 const [min,max]=panel.bounds_mm;
 const region=Math.min((w-52)*1000/(max[0]-min[0]),(h-85)*1000/(max[1]-min[1]));
 const scale=detail ? detail*region : follow ? Math.min(w,h)/420 : Math.max(.001,Math.min((w-94)/Math.max(1,right-left),(h-128)/Math.max(1,top-bottom)));
 const cx=detail===1 ? (min[0]+max[0])/2000 : follow||detail===2 ? x : (left+right)/2;
 const cy=detail===1 ? (min[1]+max[1])/2000 : follow||detail===2 ? y : (top+bottom)/2;
 const px=a=>w/2+(a-cx)*scale,py=a=>h/2-(a-cy)*scale;
 const revealed=panel.reveals.filter(e=>e[0]<=tick).length;
 const key=[w,h,scale,cx,cy,revealed].join("/");
 if(key!==cached){
   cached=key;back.width=canvas.width;back.height=canvas.height;
   const b=back.getContext("2d");b.setTransform(r*scale,0,0,-r*scale,r*px(0),r*py(0));
   b.lineCap="round";b.lineJoin="round";
   b.strokeStyle="#2e404c";b.lineWidth=(follow ? 5 : 1.4)/scale;
   roads.forEach((p,i)=>{if(appear[i]<=tick)b.stroke(p)});
   b.strokeStyle="#678591";b.lineWidth=(follow ? 8 : 3.8)/scale;b.stroke(route);
   b.strokeStyle="#afc7cd";b.lineWidth=(follow ? 1.5 : 1)/scale;b.stroke(route);
 }
 g.setTransform(1,0,0,1,0,0);g.clearRect(0,0,canvas.width,canvas.height);g.drawImage(back,0,0);
 g.setTransform(r,0,0,r,0,0);
 g.strokeStyle="#ffbf54";g.lineWidth=3;g.lineJoin="round";g.beginPath();
 for(const [a,b,mm] of points){if(mm>f.progress_mm)break;g.lineTo(px(a),py(b))}
 g.lineTo(px(x),py(y));g.stroke();
 function dot(a,b,color,rad){
  g.beginPath();g.arc(px(a),py(b),rad,0,Math.PI*2);g.fillStyle=color;g.fill();g.lineWidth=1.5;g.strokeStyle="#0c151c";g.stroke();
 }
 g.font="600 12px system-ui";g.textBaseline="middle";
 if(detail){
   const tagged=[];
   const kind=Number($("places").value);
   for(const [id,type,name,xyz] of panel.places){
     if(kind!==-1 && kind!==type)continue;
     const a=px(xyz[0]/1000),b=py(xyz[1]/1000);
     if(a<0||b<0||a>w||b>h)continue;
     dot(xyz[0]/1000,xyz[1]/1000,tint[type],type===6?2.8:4.5);
     if(kind!==-1){
       g.textAlign="left";g.fillStyle=tint[type];g.strokeStyle="#131e26";g.lineWidth=3;
       const label=type===6?name.slice(-4):labels[type];
       if(tagged.some(([u,v])=>Math.abs(u-a)<92 && Math.abs(v-b)<16))continue;
       tagged.push([a,b]);
       g.strokeText(label,a+7,b);g.fillText(label,a+7,b);
     }
   }
 }
 if(entry.cut_mm && entry.target){
   const [cost,exit,next]=entry.cut_mm;
   const a=px(exit[0]/1000),b=py(exit[1]/1000);
   g.beginPath();g.moveTo(px(x),py(y));g.lineTo(a,b);g.lineTo(px(next[0]/1000),py(next[1]/1000));
   g.strokeStyle="#6ae1c2";g.lineWidth=2;g.stroke();
   g.textAlign="left";g.fillStyle="#6ae1c2";g.fillText((cost/1e6).toFixed(2)+" км с учётом покрытия",a+6,b-10);
 }
 if(entry.site_mm){
   const a=px(entry.site_mm[0]/1000),b=py(entry.site_mm[1]/1000);
   dot(entry.site_mm[0]/1000,entry.site_mm[1]/1000,"#ed6b44",10);g.fillStyle="#10171d";g.textAlign="center";g.fillText("!",a,b);
 }
 if(entry.target && tick%trip.hz<trip.hz/2){
   const dest=points[points.length-1];
   g.beginPath();g.arc(px(dest[0]),py(dest[1]),12,0,Math.PI*2);g.strokeStyle="#ffbf54";g.lineWidth=3;g.stroke();
 }
 for(const [p,label] of [[points[0],trip.from],[points[points.length-1],trip.to]]){
   const tx=px(p[0]),ty=py(p[1]);dot(p[0],p[1],"#f4f3ea",6);
   g.textAlign=tx>w*.55?"right":"left";g.lineWidth=4;
   const at=tx+(tx>w*.55?-14:14);g.strokeText(label,at,ty);g.fillText(label,at,ty);
 }
 if(panel.worker && tick>=last && panel.worker.track.length){
   g.beginPath();
   for(const [,xyz] of panel.worker.track)g.lineTo(px(xyz[0]/1000),py(xyz[1]/1000));
   g.strokeStyle="#b894f4";g.lineWidth=2;g.stroke();
   const [,end]=panel.worker.track.at(-1);
   if(panel.worker.focus)dot(end[0]/1000,end[1]/1000,"#b894f4",6);
 }
 for(const p of f.rivals)if(p)dot(p[0],p[1],"#6ae1c2",5);
 g.save();g.translate(px(x),py(y));g.rotate(-yaw);
 g.beginPath();g.moveTo(13,0);g.lineTo(-8,8);g.lineTo(-5,0);g.lineTo(-8,-8);g.closePath();
 g.fillStyle="#ffbf54";g.fill();g.strokeStyle="#10171d";g.lineWidth=1.5;g.stroke();g.restore();
}
const events={offered:"Заказ предложен",accepted:"Заказ принят",loaded:"Груз принят",damaged:"Груз повреждён",lost:"Груз утрачен",
 parking_on:"Включён стояночный тормоз",parking_off:"Стояночный тормоз снят",
 coupled:"Прицеп сцеплен",uncoupled:"Прицеп отцеплен",hitch_refused:"Сцепка невозможна",
 approach_trailer:"Подъезд к прицепу",reverse:"Задний ход",forward:"Передний ход",gear_refused:"Остановитесь для переключения",
 rival_arrived:"Соперник сдал груз",arrived:"Прибытие",delivered:"Выгрузка",paid:"Расчёт получен",expired:"Время истекло",
 motorist:"Помощь водителя",motorist_funds:"Помощь водителя · недостаточно денег",
 rescue:"Вызов 911",rescue_funds:"911 · недостаточно денег",fuel_empty:"Бак пуст",
 hold:"Остановка",forfeited:"Отказ от заказа",cancelled:"Отмена рейса",unsafe_motion:"Движение прервано"};
function render(){
 let lo=0,hi=frames.length;
 while(hi-lo>1){let i=(lo+hi)>>1;if(frames[i].tick<=tick)lo=i;else hi=i}
 const f=frames[lo],o=f.order,done=tick>=last,settled=done&&trip.status==="paid";
 seek.value=Math.floor(tick);
 set("tick","Такт "+Math.floor(tick)+" · "+trip.hz+" Гц");
 set("location",number(f.progress_mm/1e6,1)+" / "+number(extent/1e6,1)+" км");
 set("speed",f.speed);set("unit",f.unit==="mph"?"миль/ч":"км/ч");set("rpm",f.rpm100);set("gear",f.gear);
 $("parkingLamp").hidden=!f.parking_brake;
 $("couplingLamp").hidden=!f.hitch;
 $("couplingLamp").classList.toggle("loose",f.hitch===2);
 set("couplingLamp",f.hitch===1 ? "T · Прицеп сцеплен" : f.hitch===2 ? "T · Прицеп отцеплен" : "");
 $("lamps").hidden=!f.parking_brake&&!f.hitch;
 set("rank",o ? o.place+" / "+o.field : settled ? trip.place+"-е" : "—");set("time",f.time);
 set("permits",f.licences||"—");set("expiry",f.licence_time||"—");
 set("wallet",money(f.cash_micro));
 $("wallet").title=f.fine?.payments ? "Последний штраф "+money(f.fine.last_micro) : "";
 $("service").hidden=!f.service;
 if(f.service){
  const u=f.service;
  set("fuel",number(u.litres_ml/1000,1)+" / "+number(u.capacity_ml/1000,0)+" л");
  bar("fuel",u.fuel_ppm/1e6);
  $("fuelBar").style.background=$("fuel").style.color=u.warning?"#ff907a":u.blink?"var(--gold)":"var(--aqua)";
  set("tyres","Шины "+number(u.tyres_ppm/1e4,0)+" %");
  set("brakes","Тормоза "+number(u.brakes_ppm/1e4,0)+" %")
 }
 $("skyClock").hidden=!f.weather;
 if(f.weather){
  const w=f.weather, pad=n=>String(Math.floor(n)).padStart(2,"0");
  $("skyTime").textContent=pad(w.second/3600)+":"+pad(w.second%3600/60);
  $("skyInfo").textContent=[w.shelter?"Тоннель":w.flash?"Молния":w.rain_ppm?"Дождь":w.night?"Ночь":"День",
    ["","Ближний","Дальний"][w.lights],w.wiping?"Дворники":""].filter(Boolean).join(" · ");
 }
 $("counter").hidden=!f.nearby;
 if(f.nearby){
  const n=f.nearby;
  set("action",({load:"Погрузка",workshop:"Ремонт",pump:"Заправка",hire:"Нанять водителя",buy:"Купить машину",collect:"Забрать заказ"})[n.action]);
  set("offerPrice",n.price_micro ? money(n.price_micro) : "");
 }
 $("capital").hidden=f.vehicle_price==null;
 if(f.vehicle_price!=null){
  set("investment",money(f.vehicle_price*1e6));
  bar("cash",f.f3.cash/158);bar("vehicle",f.f3.vehicle/158)
 }
 const due=f.fine?.pending_micro;
 const street=f.street, left=t=>Math.max(0,Math.ceil((t-f.tick)/120))+" с";
 const notice=street?.pursued ? "Погоня" : street?.demand_micro ? "Требуют "+money(street.demand_micro) :
     street?.escort_until ? "Охрана "+left(street.escort_until) :
     street?.truce_until ? "Мир "+left(street.truce_until) :
     street?.held ? "Задержан №"+street.held+" · "+left(street.held_until) : "";
 $("phase").style.color=(f.radar||due||street?.demand_micro)?"var(--gold)":"";
 set("phase",done ? (settled ? "Оплачен" : "Прерван") : due ? "Штраф "+money(due) :
     notice ? notice : f.radar ? "Радар" : o ? "В пути" : f.trailer_load ? "На прицепе" : "Погрузка");
 set("earn",done ? "Расчёт" : "Прогноз");
 const earned=done ? trip.transaction_micro : o?.estimate_micro;
 set("estimate",earned==null ? "—" : money(earned));bar("estimate",(earned||0)/(contract?.maximum_micro||1));
 const freight=o||f.trailer_load;
 set("health",freight ? number(freight.integrity_ppb/1e7,1)+" %" : "—");bar("health",freight ? freight.integrity_ppb/1e9 : 0);
 set("mass",freight ? number(freight.kg/1000)+" т" : "—");bar("mass",freight ? freight.mass_permille/1000 : 0);
 set("volume",freight ? number(freight.m3)+" м³" : "—");bar("volume",freight ? freight.volume_permille/1000 : 0);
 set("elapsed",clock(tick)+" / "+clock(last));
 let e=trip.events[0];for(const row of trip.events){if(row[0]>tick)break;e=row}
 for(const [at,value] of payments)if(at>=e[0]&&at<=tick)e=[at,"Переговоры по рации · −"+value];
 if(e[1]==="speeding"){
  const t=trip.tickets?.find(c=>c.tick===e[0]);
  if(t)e=[e[0],"Превышение скорости · "+number(t.speed_milli_kmh/1000,1)+" / "+t.limit_kmh+" км/ч · −"+money(t.cost_micro)]
 }
 if(e[1]==="rescue"||e[1]==="motorist"){
  const call=trip.road_calls.find(c=>c.tick===e[0]);
  if(call)e=[e[0],(call.helper?"Помощь водителя № "+call.helper:"Вызов 911")+" · −"+money(call.paid_micro)]
 }
 set("event",clock(e[0])+" · "+(events[e[1]]||e[1]));
 updatePanel();
 draw(f);
}
function pause(){cancelAnimationFrame(request);playing=false;set("play",tick>=last?"Сначала":"Пуск")}
function frame(now){
 if(!playing)return;
 tick=Math.min(last,tick+Math.min(250,now-previous)*trip.hz*Number($("rate").value)/1000);
 previous=now;render();if(tick>=last)pause();else request=requestAnimationFrame(frame);
}
function toggle(){
 if(playing)return pause();
 if(tick>=last)tick=0;
 playing=true;previous=performance.now();set("play","Пауза");request=requestAnimationFrame(frame);
}
function jump(t){tick=Math.max(0,Math.min(last,t));pause();render()}
$("play").onclick=()=>{browse=null;toggle()};
$("follow").onclick=()=>{detail=0;set("mode","Карта региона");follow=!follow;set("follow",follow?"Весь путь":"К машине");render()};
seek.oninput=()=>jump(Number(seek.value));
document.addEventListener("keydown",e=>{
 if(e.altKey||e.ctrlKey||e.metaKey||e.target.tagName==="SELECT")return;
 if(e.code==="KeyP"&&!e.repeat){e.preventDefault();page()}
 if(e.code==="Escape"){browse=null;render()}
 if(e.code==="Space"&&e.target.tagName!=="BUTTON"){e.preventDefault();toggle()}
 if(e.key==="ArrowLeft"||e.key==="ArrowRight"){
  e.preventDefault();jump(Math.floor(tick)+(e.key==="ArrowLeft"?-1:1)*(e.shiftKey?1:5*trip.hz))
 }
});
window.addEventListener("resize",render);jump(frames[1]?.tick||0);
})();
</script></body></html>)RHT";
