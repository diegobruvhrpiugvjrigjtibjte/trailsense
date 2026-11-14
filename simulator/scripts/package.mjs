import { cp, mkdir, readFile, writeFile } from "node:fs/promises";

await mkdir("dist/server", { recursive: true });
const css = await readFile("app/style.css", "utf8");
const runtime = await readFile("standalone-runtime.js", "utf8");
const labels = ["Home","Registrazione","Mappa percorso","Ritorno","Ambiente","Pressione","Sensori","Wi-Fi","Diagnostica","Tastiera"];
const buttons = labels.map((label, i) => `<button${i===0?' class="active"':""}>${label}</button>`).join("");
const indexHtml = `<!doctype html><html lang="it"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>TrailSense Display Simulator</title><style>${css}</style></head><body><main><section class="intro"><p class="eyebrow">TRAILSENSE · UI LAB</p><h1>Il display, prima dell'hardware.</h1><p>Simulazione interattiva del pannello IPS ST7735S da 80×160 pixel. Ogni quadratino visibile corrisponde a un pixel fisico.</p><div class="screen-list">${buttons}</div><button class="size-toggle">INGRANDISCI 4×</button><aside><b>Traccia GPS</b><br>La linea irregolare unisce i campioni registrati durante il movimento.</aside></section><section class="device-wrap"><div class="device actual"><div class="screen-bezel"><canvas width="80" height="160"></canvas></div><div class="controls"><button class="up">▲</button><button class="left">◀</button><button class="ok">OK</button><button class="right">▶</button><button class="down">▼</button></div></div><p class="hint">Area attiva circa 10,9 × 21,8 mm: dimensione fisica del pannello da 0,96″.</p></section></main><script>${runtime}</script></body></html>`;
await writeFile("dist/standalone.html", indexHtml);
const server = `const INDEX_HTML = ${JSON.stringify(indexHtml)};

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/" || url.pathname === "/index.html") {
      return new Response(INDEX_HTML, {
        headers: { "content-type": "text/html; charset=UTF-8" }
      });
    }
    return new Response("Not found", { status: 404 });
  }
};
`;
await writeFile("dist/server/index.js", server);
