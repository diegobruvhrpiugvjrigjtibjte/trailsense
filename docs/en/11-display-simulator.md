# 11. Display simulator

[Documentation index](../README.md) · **English** · [Italiano](../it/11-simulatore-display.md)

The simulator reproduces the 80×160 ST7735S panel in a browser: every visible
square is one physical pixel. It was used to design the screens before the
hardware existed.

**Try it online:** [trailsense.vaultsemplice.com/simulator](https://trailsense.vaultsemplice.com/simulator/)

![Simulator, track screen](../images/trail-map.webp)

## Screens

Home, Recording, Track map, Return, Environment, Pressure, Sensors, Wi-Fi,
Diagnostics and Keyboard. The arrow buttons and OK under the device move
around like the real buttons. **Enlarge 4×** switches between real size
(about 10.9 × 21.8 mm) and an integer 4× zoom without interpolation.

The track in the map screen is deliberately irregular: it joins real GPS
samples, curves and changes of pace. It is not a decorative line.

## Run it locally

The folder [`simulator/`](../../simulator) contains:

| File | Purpose |
|---|---|
| `standalone.html` | Ready-made single file, open it in any browser |
| `app/` | Next.js source (page, styles, runtime) |
| `standalone-runtime.js` | Canvas renderer used by the standalone file |
| `scripts/package.mjs` | Builds `dist/standalone.html` |

```bash
cd simulator
npm install
npm run dev        # http://localhost:3000
npm run build      # writes dist/standalone.html
```

Next: [Troubleshooting and FAQ](12-troubleshooting-faq.md).
