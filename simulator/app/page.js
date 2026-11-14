"use client";

import { useEffect, useRef, useState } from "react";

const W = 80, H = 160;
const C = {
  bg: "#0a0c10", panel: "#181c24", panelAlt: "#20252f", line: "#383f4e",
  text: "#ecf0f6", muted: "#96a0b0", disabled: "#58606e", cyan: "#00beff",
  green: "#3cd678", amber: "#ffb020", red: "#ff5248", blue: "#7ea0ff",
  purple: "#00dcbe", white: "#ffffff", status: "#12151b"
};

let FONT0 = null;

const screens = [
  { id: "home", label: "Home" },
  { id: "record", label: "Registrazione" },
  { id: "map", label: "Mappa percorso" },
  { id: "return", label: "Ritorno" },
  { id: "environment", label: "Ambiente" },
  { id: "pressure", label: "Pressione" },
  { id: "sensors", label: "Sensori" },
  { id: "wifi", label: "Wi-Fi" },
  { id: "diagnostics", label: "Diagnostica" },
  { id: "keyboard", label: "Tastiera" }
];

const menu = [
  ["Pressione", "1008 hPa", C.cyan], ["Ambiente", "22.8 C", C.amber],
  ["Posizione", "7 sat", C.green], ["Sensori", "", C.purple],
  ["Registra", "", C.red], ["Percorsi", "", C.blue],
  ["Ritorno", "", C.cyan], ["Velocita", "4.7 km/h", C.green],
  ["Wi-Fi", "connesso", C.blue], ["Impostaz.", "", C.purple],
  ["Calibrazione", "", C.amber], ["Diagnostica", "", C.green]
];

function text(ctx, s, x, y, color = C.text, size = 6, align = "left") {
  if (!FONT0) return;
  const scale = Math.max(1, Math.round(size / 7));
  const width = s.length * 6 * scale;
  let ox = Math.round(x);
  if (align === "center") ox -= Math.floor(width / 2);
  if (align === "right") ox -= width;
  ctx.fillStyle = color;
  [...s].forEach((ch, index) => {
    const code = ch.charCodeAt(0) & 255;
    for (let col = 0; col < 5; col++) {
      const bits = FONT0[code * 5 + col] || 0;
      for (let row = 0; row < 8; row++) {
        if (bits & (1 << row)) {
          ctx.fillRect(ox + (index * 6 + col) * scale,
            Math.round(y) + row * scale, scale, scale);
        }
      }
    }
  });
}

function line(ctx, points, color, width = 1) {
  ctx.strokeStyle = color;
  ctx.lineWidth = width;
  ctx.beginPath();
  points.forEach(([x, y], i) => i ? ctx.lineTo(x, y) : ctx.moveTo(x, y));
  ctx.stroke();
}

function status(ctx, rec = false, warning = false) {
  ctx.fillStyle = "#091720"; ctx.fillRect(0, 0, W, 13);
  text(ctx, "GPS", 2, 3, C.green, 5);
  text(ctx, "7", 16, 3, C.white, 5);
  if (rec) { ctx.fillStyle = C.red; ctx.fillRect(23, 4, 4, 4); }
  text(ctx, "14:35", 40, 3, C.text, 5, "center");
  text(ctx, warning ? "!" : "W", 65, 3, warning ? C.amber : C.cyan, 5);
  ctx.strokeStyle = C.muted; ctx.strokeRect(72, 3, 6, 6);
  ctx.fillStyle = C.line; ctx.fillRect(73, 4, 2, 4);
  ctx.fillStyle = warning ? C.amber : C.cyan; ctx.fillRect(0, 12, W, 1);
}

function title(ctx, s, color = C.cyan) {
  text(ctx, s.toUpperCase(), 3, 16, color, 7);
  ctx.fillStyle = C.line; ctx.fillRect(2, 26, 76, 1);
}

function drawHome(ctx, selected) {
  status(ctx);
  const first = Math.min(Math.max(selected - 2, 0), menu.length - 4);
  for (let i = 0; i < 4; i++) {
    const idx = first + i, y = 15 + i * 35, active = idx === selected;
    ctx.fillStyle = active ? "#173648" : C.panel; ctx.fillRect(2, y, 73, 32);
    ctx.fillStyle = menu[idx][2]; ctx.fillRect(2, y, 3, 32);
    ctx.fillStyle = menu[idx][2]; ctx.fillRect(8, y + 8, 12, 12);
    text(ctx, menu[idx][0], 23, y + 5, active ? C.white : C.text, 6);
    if (menu[idx][1]) text(ctx, menu[idx][1], 23, y + 17, C.muted, 5);
    if (active) { text(ctx, ">", 68, y + 11, C.cyan, 7); }
  }
  ctx.fillStyle = C.line; ctx.fillRect(77, 15, 1, 140);
  ctx.fillStyle = C.cyan; ctx.fillRect(77, 15 + first * 9, 1, 28);
}

const track = [[7,126],[12,117],[16,108],[14,98],[22,91],[31,93],[35,82],
  [43,76],[39,66],[47,58],[58,55],[65,44],[62,35],[70,29]];

function drawMap(ctx, mode) {
  status(ctx, mode === "record");
  title(ctx, mode === "return" ? "RITORNO" : mode === "record" ? "REGISTRA" : "PERCORSO",
    mode === "return" ? C.cyan : C.red);
  ctx.fillStyle = "#09151d"; ctx.fillRect(3, 29, 74, 112);
  for (let x = 8; x < 78; x += 10) { ctx.fillStyle = "#102531"; ctx.fillRect(x, 29, 1, 112); }
  for (let y = 39; y < 141; y += 10) { ctx.fillStyle = "#102531"; ctx.fillRect(3, y, 74, 1); }
  if (mode === "return") {
    line(ctx, track.slice(0, 8), "#526876", 2);
    line(ctx, track.slice(7), C.cyan, 2);
  } else {
    line(ctx, track, mode === "record" ? C.red : C.blue, 2);
  }
  track.forEach(([x,y], i) => {
    if (i % 3 === 0) { ctx.fillStyle = C.white; ctx.fillRect(x - 1, y - 1, 2, 2); }
  });
  const p = mode === "return" ? track[7] : track[track.length - 1];
  ctx.fillStyle = C.white; ctx.fillRect(p[0] - 2, p[1] - 2, 5, 5);
  if (mode === "return") {
    ctx.fillStyle = C.amber;
    ctx.beginPath(); ctx.moveTo(43, 48); ctx.lineTo(39, 58); ctx.lineTo(47, 58); ctx.fill();
    text(ctx, "280 m", 40, 144, C.white, 6, "center");
    text(ctx, "SU TRACCIA", 40, 152, C.green, 5, "center");
  } else {
    text(ctx, "50 m", 59, 132, C.muted, 5);
    ctx.fillStyle = C.white; ctx.fillRect(57, 138, 18, 1);
    text(ctx, mode === "record" ? "00:18  24 pt" : "1.24 km", 4, 146, C.text, 5);
  }
}

function graph(ctx, values, box, color) {
  const [x,y,w,h] = box;
  ctx.strokeStyle = C.line; ctx.strokeRect(x,y,w,h);
  const lo = Math.min(...values), hi = Math.max(...values);
  line(ctx, values.map((v,i) => [x + i*(w-2)/(values.length-1)+1,
    y+h-2-(v-lo)/(hi-lo||1)*(h-4)]), color, 1);
}

function drawEnvironment(ctx) {
  status(ctx); title(ctx, "AMBIENTE", C.amber);
  text(ctx, "22.8", 39, 34, C.amber, 17, "center"); text(ctx, "C", 66, 42, C.muted, 7);
  text(ctx, "UMIDITA", 5, 60, C.muted, 5); text(ctx, "46.2 %", 75, 59, C.cyan, 7, "right");
  text(ctx, "PRESSIONE", 5, 72, C.muted, 5); text(ctx, "1008.4", 75, 71, C.green, 7, "right");
  graph(ctx, [20,21,20.5,22,22.4,21.8,22.8,23,22.8], [4,87,72,45], C.amber);
  text(ctx, "min 21.2  max 23.1", 40, 137, C.muted, 5, "center");
  text(ctx, "OK registra", 40, 151, C.text, 5, "center");
}

function drawPressure(ctx) {
  status(ctx); title(ctx, "PRESSIONE", C.cyan);
  text(ctx, "P / QUOTA", 4, 31, C.muted, 5);
  ctx.strokeStyle = C.line; ctx.strokeRect(4, 40, 72, 79);
  const pts = [[9,48],[18,57],[29,69],[40,82],[53,96],[68,111]];
  line(ctx, pts, C.cyan, 1);
  pts.forEach(([x,y]) => { ctx.fillStyle=C.white; ctx.fillRect(x-1,y-1,3,3); });
  text(ctx, "r = -0.997", 40, 124, C.green, 6, "center");
  text(ctx, "-0.119 hPa/m", 40, 136, C.text, 6, "center");
  text(ctx, "6 misure", 40, 150, C.muted, 5, "center");
}

function drawSensors(ctx) {
  status(ctx); title(ctx, "SENSORI", C.purple);
  [["BME280","OK 0x76",C.green],["MPU6050","OK 0x68",C.green],["GPS","7 SAT",C.green],
   ["ACC","0.01 0.03 1.00",C.text],["GYRO","0.2 -0.1 0.0",C.text],
   ["ROLL","-1.7 deg",C.cyan],["PITCH","0.6 deg",C.cyan]].forEach((r,i)=>{
     text(ctx,r[0],4,32+i*16,C.muted,5); text(ctx,r[1],76,31+i*16,r[2],6,"right");
     ctx.fillStyle=C.line;ctx.fillRect(3,42+i*16,74,1);
   });
}

function drawWifi(ctx) {
  status(ctx); title(ctx, "WI-FI", C.blue);
  text(ctx, "STATO", 4, 33, C.muted, 5); text(ctx, "CONNESSO", 75, 32, C.green, 6, "right");
  text(ctx, "TrailNet", 4, 49, C.white, 7); text(ctx, "-54 dBm", 75, 50, C.cyan, 5, "right");
  text(ctx, "192.168.1.42", 4, 64, C.muted, 5);
  [["Cerca reti",C.blue],["Sincronizza ora",C.cyan],["Spegni Wi-Fi",C.red]].forEach((r,i)=>{
    ctx.fillStyle=i===0?"#173648":C.panel;ctx.fillRect(3,81+i*22,74,18);
    text(ctx,r[0],7,86+i*22,r[1],6);
  });
  text(ctx, "NTP 14:35:22", 40, 151, C.green, 5, "center");
}

function drawDiagnostics(ctx) {
  status(ctx); title(ctx, "DIAGNOSTICA", C.green);
  [["PSRAM","8.0 MB","OK"],["FLASH","16 MB","OK"],["LITTLEFS","14.2 MB","OK"],
   ["BME280","0x76","OK"],["MPU6050","0x68","OK"],["GPS","UART1","OK"],
   ["STACK MIN","1824 B","OK"]].forEach((r,i)=>{
    text(ctx,r[0],4,32+i*16,C.muted,5); text(ctx,r[1],57,31+i*16,C.text,5,"right");
    text(ctx,r[2],76,31+i*16,C.green,5,"right");
  });
  text(ctx, "DESTRA: TEST", 40, 149, C.cyan, 5, "center");
}

function drawKeyboard(ctx, cursor) {
  status(ctx); title(ctx, "NOME TRACCIA", C.cyan);
  ctx.fillStyle=C.panel;ctx.fillRect(3,29,74,15);text(ctx,"Monte_01",6,33,C.white,6);
  const keys=["abcdef","ghijkl","mnopqr","stuvwx","yz0123"," AB<XOKES."];
  keys.forEach((row,r)=>[...row.slice(0,6)].forEach((k,c)=>{
    const active=r*6+c===cursor,x=1+c*13,y=49+r*16;
    ctx.fillStyle=active?C.cyan:C.panel;ctx.fillRect(x,y,12,15);
    text(ctx,k,x+6,y+4,active?C.bg:C.text,6,"center");
  }));
  text(ctx, "OK lungo: salva", 40, 149, C.muted, 5, "center");
}

function drawRecord(ctx) {
  status(ctx, true); title(ctx, "REGISTRA", C.red);
  text(ctx, "IN CORSO", 40, 32, C.red, 7, "center");
  text(ctx, "00:18:42", 40, 47, C.white, 12, "center");
  [["DISTANZA","1.24 km"],["PUNTI","384"],["SALITA","86 m"],["VELOCITA","4.7 km/h"]]
   .forEach((r,i)=>{text(ctx,r[0],5,69+i*16,C.muted,5);text(ctx,r[1],75,68+i*16,C.text,7,"right");});
  ctx.fillStyle=C.red;ctx.fillRect(4,137,72,1);
  text(ctx, "OK pausa  > mappa", 40, 147, C.muted, 5, "center");
}

function render(ctx, screen, selected, cursor) {
  ctx.imageSmoothingEnabled = false;
  ctx.fillStyle = C.bg; ctx.fillRect(0,0,W,H);
  if(screen==="home") drawHome(ctx,selected);
  else if(screen==="record") drawRecord(ctx);
  else if(screen==="map") drawMap(ctx,"map");
  else if(screen==="return") drawMap(ctx,"return");
  else if(screen==="environment") drawEnvironment(ctx);
  else if(screen==="pressure") drawPressure(ctx);
  else if(screen==="sensors") drawSensors(ctx);
  else if(screen==="wifi") drawWifi(ctx);
  else if(screen==="diagnostics") drawDiagnostics(ctx);
  else drawKeyboard(ctx,cursor);
}

export default function Page() {
  const canvas = useRef(null);
  const [screen,setScreen]=useState("home");
  const [selected,setSelected]=useState(0);
  const [cursor,setCursor]=useState(0);
  const [fontReady,setFontReady]=useState(false);
  const [actualSize,setActualSize]=useState(true);
  const current=screens.findIndex(s=>s.id===screen);
  useEffect(()=>{
    fetch("/glcdfont.h").then(r=>r.text()).then(raw=>{
      const body=raw.slice(raw.indexOf("font[]"));
      FONT0=(body.match(/0x[0-9a-fA-F]{2}/g)||[]).map(v=>parseInt(v,16));
      setFontReady(true);
    });
  },[]);
  useEffect(()=>{const ctx=canvas.current?.getContext("2d");if(ctx)render(ctx,screen,selected,cursor);},
    [screen,selected,cursor,fontReady]);

  const press=(key)=>{
    if(screen==="home"){
      if(key==="up")setSelected(v=>(v+menu.length-1)%menu.length);
      if(key==="down")setSelected(v=>(v+1)%menu.length);
      if(key==="ok"||key==="right"){
        const map={0:"pressure",1:"environment",3:"sensors",4:"record",6:"return",8:"wifi",11:"diagnostics"};
        setScreen(map[selected]||"map");
      }
    }else if(screen==="keyboard"){
      if(key==="left")setCursor(v=>(v+35)%36);if(key==="right")setCursor(v=>(v+1)%36);
      if(key==="up")setCursor(v=>(v+30)%36);if(key==="down")setCursor(v=>(v+6)%36);
      if(key==="ok")setScreen("record");
    }else{
      if(key==="left")setScreen("home");
      if(key==="right")setScreen(screens[(current+1)%screens.length].id);
      if(key==="up")setScreen(screens[(current+screens.length-1)%screens.length].id);
      if(key==="down")setScreen(screens[(current+1)%screens.length].id);
      if(key==="ok"&&screen==="record")setScreen("map");
    }
  };

  return <main>
    <section className="intro">
      <p className="eyebrow">TRAILSENSE · UI LAB</p>
      <h1>Il display, prima dell’hardware.</h1>
      <p>Simulazione interattiva del pannello IPS ST7735S da 80×160 pixel.
        Ogni quadratino visibile corrisponde a un pixel fisico.</p>
      <div className="screen-list">
        {screens.map(s=><button key={s.id} className={screen===s.id?"active":""}
          onClick={()=>setScreen(s.id)}>{s.label}</button>)}
      </div>
      <button className="size-toggle" onClick={()=>setActualSize(v=>!v)}>
        {actualSize ? "INGRANDISCI 4×" : "DIMENSIONE REALE 0,96″"}
      </button>
      <aside><b>Nota sulla mappa</b><br/>La traccia è volutamente irregolare:
        unisce campioni GPS reali, curve e variazioni del passo. Non è una linea
        decorativa né una strada inventata.</aside>
    </section>
    <section className="device-wrap">
      <div className={`device ${actualSize ? "actual" : "zoom"}`}>
        <div className="screen-bezel"><canvas ref={canvas} width="80" height="160"/></div>
        <div className="controls">
          <button className="up" onClick={()=>press("up")}>▲</button>
          <button className="left" onClick={()=>press("left")}>◀</button>
          <button className="ok" onClick={()=>press("ok")}>OK</button>
          <button className="right" onClick={()=>press("right")}>▶</button>
          <button className="down" onClick={()=>press("down")}>▼</button>
        </div>
      </div>
      <p className="hint">{actualSize
        ? "Area attiva circa 10,9 × 21,8 mm: dimensione fisica del pannello da 0,96″."
        : "Ingrandimento intero 4× senza interpolazione: ogni pixel resta netto."}</p>
    </section>
  </main>;
}
