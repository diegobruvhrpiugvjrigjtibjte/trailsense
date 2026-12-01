# 11. Simulatore del display

[Indice della documentazione](../README.md) · [English](../en/11-display-simulator.md) · **Italiano**

Il simulatore riproduce il pannello ST7735S 80×160 nel browser: ogni quadratino
è un pixel fisico. È servito a progettare le schermate prima dell'hardware.

**Provalo online:** [trailsense.vaultsemplice.com/simulator](https://trailsense.vaultsemplice.com/simulator/)

![Simulatore, schermata percorso](../images/trail-map.webp)

## Schermate

Home, Registrazione, Mappa percorso, Ritorno, Ambiente, Pressione, Sensori,
Wi-Fi, Diagnostica e Tastiera. Le frecce e OK sotto il dispositivo funzionano
come i pulsanti veri. **Ingrandisci 4×** passa dalla dimensione reale (circa
10,9 × 21,8 mm) a uno zoom intero 4× senza interpolazione.

La traccia nella mappa è volutamente irregolare: unisce campioni GPS reali,
curve e cambi di passo. Non è una linea decorativa.

## Avviarlo in locale

La cartella [`simulator/`](../../simulator) contiene:

| File | A cosa serve |
|---|---|
| `standalone.html` | File unico già pronto, si apre in qualsiasi browser |
| `app/` | Sorgente Next.js (pagina, stili, runtime) |
| `standalone-runtime.js` | Renderer su canvas usato dal file unico |
| `scripts/package.mjs` | Genera `dist/standalone.html` |

```bash
cd simulator
npm install
npm run dev        # http://localhost:3000
npm run build      # scrive dist/standalone.html
```

Avanti: [Problemi, FAQ e sicurezza](12-problemi-faq.md).
