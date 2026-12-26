#pragma once
constexpr auto report_begin = u8R"HT(<!doctype html>
<html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>reHT2 · Бортовой журнал</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#f3f4f0;color:#142f38;font:15px "Segoe UI",Arial,sans-serif;font-variant-numeric:tabular-nums}
main{width:min(1240px,93%);margin:0 auto 30px}
header,.row,.controls,.title,.legend{display:flex;align-items:center;gap:14px}
header{height:74px;border-bottom:1px solid #c9d4d0}header strong{font-size:25px;letter-spacing:-1px}
.muted,small{color:#546e73}small,.tag{font-weight:600;letter-spacing:.09em;font-size:12px}
h1{font-size:clamp(25px,3vw,42px);letter-spacing:-.04em;margin:0;font-weight:650}h1 i{font-style:normal;color:#168373;font-weight:400}
.title{padding:22px 0;justify-content:space-between;flex-wrap:wrap}
.tag{color:#11685e;background:#d3eee2;border-radius:5px;padding:9px 13px}.bad{background:#ffdfcd;color:#8e3211}
.board{display:grid;grid-template-columns:minmax(0,1fr) 315px;gap:18px}
.box{border-radius:14px;background:white;border:1px solid #d5dfdc;overflow:hidden}
#mapbox{position:relative;background:#e2ebe6}
canvas{display:block;width:100%}#map{height:clamp(325px,47vh,560px)}
.legend{padding:12px 20px;gap:20px;font-size:13px;border-bottom:1px solid #e2e8e5;flex-wrap:wrap}
.legend span{display:flex;align-items:center;gap:7px}.dot{width:9px;height:9px;border-radius:50%;background:#e76520}
#location{margin-left:auto;font:600 14px Consolas,monospace}
.controls{padding:17px 20px;flex-wrap:wrap;gap:12px}
button,select{cursor:pointer;background:#173c42;color:white;font:inherit;border:0;border-radius:7px;padding:10px 15px}
button:hover{background:#19615d}#play{min-width:106px}
select{background:#eff4f1;color:inherit;padding:9px}
#track{width:100%;cursor:pointer;accent-color:#147d70;margin:0}
#clock{font:600 14px Consolas,monospace}
#speed{font-weight:650;margin-left:auto}
aside{padding:22px 24px}h2{font-size:18px;margin:0 0 16px}
.stats{display:grid;grid-template-columns:1fr 1fr;gap:15px 9px;margin:0 0 18px}
.stats span{font-size:13px;color:#577075}.stats b{font-size:20px;font-weight:600;display:block;margin-top:3px;white-space:nowrap}
#log{padding:15px 0 0;border-top:1px solid #dae2df}
#log button{background:transparent;color:#60757a;display:flex;align-items:center;gap:9px;padding:7px 4px;width:100%;font-size:14px}
#log button:hover{background:#edf5f2}
#log button:before{content:"";width:9px;height:9px;border-radius:50%;background:#c9d3d0;flex-shrink:0}
#log button.seen:before{background:#128171}#log button.seen{color:#153b43}
#log button.active{font-weight:700}#log button.active:before{background:#e76520}
time{font:13px Consolas,monospace;margin-left:auto}
#toggle{position:absolute;right:14px;top:14px;background:#fff;color:#12383a;border:1px solid #ccd8d4;font-size:13px}
footer{display:flex;justify-content:space-between;gap:16px;flex-wrap:wrap;padding:16px 0;font-size:13px}
@media(max-width:850px){.board{grid-template-columns:1fr}#map{height:360px}.legend{gap:12px}#location{display:none}.controls{padding:13px}header{height:60px}.title{padding:17px 0}.stats{grid-template-columns:repeat(auto-fit,minmax(110px,1fr))}}
</style>
<main>
<header><svg width="37" height="37" viewBox="0 0 38 38" aria-hidden="true"><rect width="38" height="38" rx="9" fill="#163d44"/><path d="M8 28 17 10h13M16 28l6-12h8" stroke="#fff" stroke-width="3" fill="none"/><circle cx="27" cy="27" r="4" fill="#ff8646"/></svg><strong>reHT2</strong><span class="muted">Бортовой журнал</span><small style="margin-left:auto">P6 / 01</small></header>
<div class="title"><h1>Рейс <span id="from"></span> <i>→</i> <span id="to"></span></h1><span id="result" class="tag"></span></div>
<div class="board"><section class="box">
<div id="mapbox"><canvas id="map" aria-label="Маршрут и движение машин"></canvas><button id="toggle">Следить за машиной</button></div>
<div class="legend"><span><i class="dot"></i>Фургон</span><span><i class="dot" style="background:#067967"></i>Пройдено</span><span><i class="dot" style="background:#536d92"></i>Трафик</span><span id="location"></span></div>
<div class="controls"><input id="track" type="range" min="0" aria-label="Время поездки"><button id="play">▶ Повтор</button>
<select id="rate" aria-label="Скорость повтора"><option>1×</option><option>4×</option><option selected>16×</option><option>32×</option></select>
<span id="clock"></span><span id="speed"></span></div></section>
<aside class="box"><h2>Путевой лист</h2><div class="stats">
<span>Груз<b id="mass"></b></span><span>Путь<b id="length"></b></span><span>Срок<b id="deadline"></b></span><span>Оплата<b id="fee"></b></span></div>
<div id="log"><h2>События рейса</h2></div></aside></div>
<footer class="muted"><span id="note"></span><span>Профиль courier-v1 · 120 Гц · Расчёт reHT2</span></footer>
</main>
<script type="application/json" id="trip">)HT";
constexpr auto report_end = u8R"HT(</script>
<script>
"use strict";
const $=id=>document.getElementById(id), d=JSON.parse($('trip').textContent), P=d.points,S=d.samples;
const fmt=t=>[Math.floor(t/7200),Math.floor(t/120)%60].map(v=>String(v).padStart(2,'0')).join('∶');
const km=x=>(x/1e6).toFixed(3).replace('.',',')+' км';
const events={offered:'Заказ доступен',accepted:'Принят',loaded:'Погружено',arrived:'Прибытие',delivered:'Разгружено',paid:'Оплачено',expired:'Срок истёк',cancelled:'Отмена',hold:'Задержка',released:'Выезд'};
for(const k of ['from','to'])$(k).textContent=d[k];
$('mass').textContent=d.kg+' кг'; $('length').textContent=km(d.length_mm);$('deadline').textContent=fmt(d.deadline_tick);
$('fee').textContent=(d.paid_cents/100).toFixed(2).replace('.',',')+' $';
$('result').textContent=({paid:'ДОСТАВЛЕНО',saved:'СОХРАНЕНО',failed:'РЕЙС ПРЕРВАН'})[d.status];
$('result').classList.toggle('bad',d.status==='failed');
$('note').textContent='WAY · '+d.legs.length+' участков'+(d.closed?' · Закрыт '+d.closed:'')+' · Seed '+d.seed;
const slider=$('track'), map=$('map'), ctx=map.getContext('2d'), begin=S[0][0], end=d.tick;
let tick=Math.max(begin,Math.floor(end*.41)),playing=false,focus=false,prev=0;
slider.min=begin;slider.max=end;
function jump(t){tick=Math.max(begin,Math.min(end,t));render()}
const log=d.events.map(([at,type])=>{
  const b=document.createElement('button'),time=document.createElement('time');
  b.textContent=events[type]||type;time.textContent=fmt(at);b.append(time);b.onclick=()=>{pause();jump(at)};
  b.disabled=at<begin;$('log').append(b);return b
});
function lerp(rows,x,idx){
 let l=0,r=rows.length-1;
 while(l+1<r){let i=(l+r)>>1;if(rows[i][idx]<=x)l=i;else r=i}
 const a=rows[l],b=rows[r],f=Math.min(1,Math.max(0,(x-a[idx])/(b[idx]-a[idx]||1)));
 return a.map((v,k)=>v+(b[k]-v)*f)
}
const bounds=P.reduce((a,[x,y])=>[Math.min(a[0],x),Math.min(a[1],y),Math.max(a[2],x),Math.max(a[3],y)],[Infinity,Infinity,-Infinity,-Infinity]);
function render(){
 const [,dist,vel,...cars]=lerp(S,tick,0),van=lerp(P,dist,2),w=map.clientWidth,h=map.clientHeight,u=Math.min(2,devicePixelRatio||1);
 slider.value=tick;$('clock').textContent=fmt(tick)+' / '+fmt(end);
 $('speed').textContent=Math.round(vel/1000)+' км/ч';
 const leg=d.legs.find(v=>v[1]>=dist)||d.legs[d.legs.length-1];
 $('location').textContent=leg[0].replace(/^room_/,'').toUpperCase()+'   ·   '+km(dist);
 log.forEach((b,i)=>{const seen=d.events[i][0]<=tick;b.classList.toggle('seen',seen);b.classList.toggle('active',seen&&(!log[i+1]||d.events[i+1][0]>tick))});
 map.width=Math.round(w*u);map.height=Math.round(h*u);ctx.scale(u,u);
 const [x0,y0,x1,y1]=bounds, scale=focus?w/1200:Math.min((w-105)/Math.max(x1-x0,80),(h-135)/Math.max(y1-y0,80));
 const cx=focus?van[0]:(x0+x1)/2,cy=focus?van[1]:(y0+y1)/2;
 const X=x=>w/2+(x-cx)*scale,Y=y=>h/2-(y-cy)*scale;
 function line(col,n){ctx.lineWidth=n;ctx.strokeStyle=col;ctx.lineJoin='round';ctx.lineCap='round';ctx.stroke()}
 const step=Math.pow(10,Math.floor(Math.log10(350/scale))),grid=step*scale;
 ctx.beginPath();
 for(let x=X(0)%grid;x<w;x+=grid){ctx.moveTo(x,0);ctx.lineTo(x,h)}
 for(let y=Y(0)%grid;y<h;y+=grid){ctx.moveTo(0,y);ctx.lineTo(w,y)}
 line('#d0ded8',.8);
 ctx.beginPath();
 for(const a of d.roads){
  ctx.moveTo(X(a[0]),Y(a[1]));
  for(let i=2;i<a.length;i+=2)ctx.lineTo(X(a[i]),Y(a[i+1]))
 }
 line('#c1d0cc',focus?8:4);line('#fff',focus?5:2.5);
 ctx.beginPath();for(const [x,y] of P)ctx.lineTo(X(x),Y(y));
 line('#fff',11);line('#829b9b',6);
 ctx.beginPath();for(const [x,y,mm] of P){if(mm>dist)break;ctx.lineTo(X(x),Y(y))}
 ctx.lineTo(X(van[0]),Y(van[1]));line('#067967',6);
 function dot(p,r,col){ctx.beginPath();ctx.arc(X(p[0]),Y(p[1]),r,0,Math.PI*2);ctx.fillStyle=col;ctx.fill();line('#fff',2.5)}
 for(const [p,label] of [[P[0],d.from],[P[P.length-1],d.to]]){
  dot(p,7,'#173c42');const x=X(p[0]),y=Y(p[1]);
  ctx.fillStyle='#173c42';ctx.fillRect(x-25,y-42,50,26);ctx.fillStyle='#fff';ctx.font='bold 14px Consolas,monospace';ctx.textAlign='center';ctx.fillText(label,x,y-24)
 }
 cars.forEach((mm,i)=>{if(mm<d.traffic[i][1])dot(lerp(P,mm,2),5.5,'#536d92')});
 dot(van,10,'#e76520');dot(van,2,'#fff');
 ctx.fillStyle='#264b4b';ctx.textAlign='left';ctx.font='600 12px Segoe UI, sans-serif';
 ctx.fillRect(18,h-18,grid,2);ctx.fillText(step+' м',18,h-25);
}
function pause(){playing=false;$('play').textContent='▶ Повтор'}
function frame(now){
 if(!playing)return;
 jump(tick+(now-prev)*.12*parseInt($('rate').value));prev=now;
 if(tick>=end)pause();else requestAnimationFrame(frame)
}
$('play').onclick=()=>{
 if(playing)return pause();
 if(tick>=end||!prev)tick=begin;
 prev=performance.now();playing=true;$('play').textContent='Ⅱ Пауза';requestAnimationFrame(frame)
};
$('toggle').onclick=()=>{focus=!focus;$('toggle').textContent=focus?'Весь маршрут':'Следить за машиной';render()};
slider.oninput=()=>{pause();prev=performance.now();jump(Number(slider.value))};
window.addEventListener('resize',render);render();
</script></html>)HT";
