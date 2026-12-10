// Debug page served from the access point at http://192.168.4.1
#pragma once
#include <Arduino.h>

static const char WEBPAGE[] PROGMEM = R"HTML(<!doctype html>
<html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>bikelight</title>
<style>
 body{background:#0b0b10;color:#dde;font:15px/1.5 -apple-system,system-ui,sans-serif;margin:0;padding:16px;max-width:460px;margin:auto}
 h1{font-size:18px;margin:0 0 8px;letter-spacing:.08em}
 canvas{display:block;margin:8px auto;width:260px;height:260px}
 table{width:100%;border-collapse:collapse}
 td{padding:3px 0;border-bottom:1px solid #223}
 td:last-child{text-align:right;font-variant-numeric:tabular-nums;color:#fff}
 button{background:#1c1c2a;color:#dde;border:1px solid #446;border-radius:8px;padding:9px 12px;margin:3px;font-size:15px}
 .row{text-align:center;margin:10px 0}
 small{color:#889}
</style></head><body>
<h1>BIKELIGHT</h1>
<canvas id="c" width="520" height="520"></canvas>
<div class="row">
 <button onclick="s('d=-0.02')">&#8630; top</button>
 <button onclick="s('d=-0.0025')">&lsaquo;</button>
 <button onclick="s('d=0.0025')">&rsaquo;</button>
 <button onclick="s('d=0.02')">top &#8631;</button><br>
 <button onclick="s('rev=1')">flip strip direction</button>
 <button onclick="s('next=1')">next look</button><br>
 <small>A white blip marks the top of the wheel while this page is up.<br>
 Nudge until it sits at the top; flip if it runs away when you turn the wheel.</small>
</div>
<table id="t"></table>
<script>
const rows=[['state','st'],['wifi','ap'],['IMU','imu'],['accel x / y / z (g)','acc'],['gyro z (deg/s)','dps'],
['wheel rpm','rpm'],['speed (km/h)','kmh'],['up angle (deg)','up'],['gravity lock','lock'],['gyro bias (deg/s)','bias'],
['mount radius (cm)','rcm'],['frames/s','fps'],['strip current (mA)','ma'],['brightness','bri'],
['look','look'],['sparkle','spk'],['stars','stars'],['strip offset / reversed','geo'],['uptime (s)','t']];
const T=document.getElementById('t');
T.innerHTML=rows.map(r=>`<tr><td>${r[0]}</td><td id="v_${r[1]}">-</td></tr>`).join('');
const cv=document.getElementById('c'),g=cv.getContext('2d');
function draw(j){
 g.fillStyle='#0b0b10';g.fillRect(0,0,520,520);
 const n=j.leds.length/6,R=215,r=Math.max(3,Math.min(9,600/n));
 for(let i=0;i<n;i++){
  const a=2*Math.PI*(j.w0+j.dir*i/n);
  g.fillStyle='#'+j.leds.substr(i*6,6);
  g.beginPath();g.arc(260+R*Math.sin(a),260-R*Math.cos(a),r,0,7);g.fill();
 }
 g.fillStyle='#556';g.font='22px sans-serif';g.textAlign='center';g.fillText('up',260,80);g.fillText('▲',260,58);
}
async function tick(){
 try{
  const j=await (await fetch('/j')).json();
  for(const k in j){const e=document.getElementById('v_'+k);if(e)e.textContent=j[k];}
  draw(j);
 }catch(e){document.getElementById('v_ap').textContent='disconnected';}
 setTimeout(tick,250);
}
function s(q){fetch('/set?'+q);}
tick();
</script></body></html>
)HTML";
