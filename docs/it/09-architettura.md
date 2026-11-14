# 9. Architettura

[Indice della documentazione](../README.md) · [English](../en/09-architecture.md) · **Italiano**

Per chi deve modificare il firmware. Le scelte sono motivate, non solo
descritte: se qualcosa sembra strano, la ragione è qui o nel commento in testa
al file corrispondente.

## Principi

- **I dati vanno in una direzione.** I produttori (sensori, GPS) pubblicano
  snapshot immutabili in `SystemState`; i consumatori (interfaccia,
  navigazione) ne prendono una copia. Nessuno chiama all'indietro.
- **Nessun modulo conosce l'interfaccia.** L'unico punto in cui i pezzi si
  toccano è `AppController`.
- **Ogni guasto è opzionale.** Nessuna inizializzazione fallita blocca l'avvio.
  Con il barometro guasto resta un registratore GPS funzionante, e lo dice.
- **Un dato inaffidabile si dichiara.** Mai un numero verosimile al posto di
  "non lo so".

## Livelli

```
                    ┌─────────────────────────────┐
                    │      ui/  (schermate)        │
                    │   ScreenManager, StatusBar   │
                    └──────────────┬──────────────┘
                                   │ legge copie
                    ┌──────────────▼──────────────┐
                    │  core/SystemState (mutex)    │
                    │  core/EventBus (coda+allarmi)│
                    └──────────────▲──────────────┘
                                   │ pubblica
    ┌──────────┬──────────┬────────┴────┬───────────┬──────────┐
    │ sensors/ │   gps/   │ navigation/ │  storage/ │  wifi/   │
    └────┬─────┴────┬─────┴──────┬──────┴─────┬─────┴────┬─────┘
    ┌────▼──────────▼────────────▼────────────▼──────────▼─────┐
    │ board/ (I2CBus, BoardConfig)  display/  input/  utils/    │
    └───────────────────────────────────────────────────────────┘
      moduli laterali: web/ (hotspot), ble/ (GATT), script/ (motore), console/
```

`core/AppController` costruisce tutto, crea i task e collega i pezzi. È l'unico
file che include mezzo progetto, apposta: l'accoppiamento sta in un posto solo.

## Struttura dei sorgenti

```
src/
  main.cpp          punto di ingresso, solo setup()/loop()
  Config.h          frequenze, soglie, timeout, dimensioni, flag
  board/            BoardConfig.h (TUTTI i GPIO), I2CBus, BoardDiagnostics
  core/             SystemState, EventBus, AppController
  display/          LGFX_Config, DisplayManager, Theme, Fonts, Icons, Widgets
  input/            InputEvent, ButtonManager
  sensors/          BME280Manager, MPU6050Manager, SensorFusion, Barometry, BatteryManager
  gps/              GPSFix, GPSManager
  navigation/       NavigationMath, TrackProjection, TrackSimplifier, TrackRecorder, TrackNavigator
  storage/          CRC, TrackFormat, StorageManager, TrackStorage, SettingsStorage, ExperimentStorage
  wifi/             WiFiManager, TimeSyncManager
  web/              LocalWebServer (hotspot, pagine tastiera e velocità)
  ble/              BleInputServer (servizio GATT)
  script/           Lexer, AST, Parser, Interprete, Value
  console/          CommandConsole (export USB)
  ui/               Screen, ScreenManager, StatusBar e le schermate
  utils/            Logger, TimeUtils, MathUtils, MemoryUtils
```

## Task FreeRTOS

Il core 0 ospita già lo stack Wi-Fi, quindi i task sensibili alla latenza
stanno sul core 1.

| Task | Periodo | Prio | Core | Stack | Cosa fa |
|---|---|---|---|---|---|
| **IMU** | 10 ms (100 Hz) | 6 | 1 | 4 096 | Legge l'MPU6050, avanza il filtro Mahony |
| **GPS** | 20 ms | 5 | 1 | 4 608 | Svuota la FIFO UART, valida il fix |
| **Input** | 10 ms (100 Hz) | 4 | 1 | 3 072 | Campiona i 5 pulsanti |
| **Nav** | 200 ms (5 Hz) | 3 | 1 | 6 144 | Registratore + navigatore + heading |
| **Env** | 500 ms (2 Hz) | 2 | 1 | 3 072 | Legge il BME280 |
| **UI** | 33–100 ms | 2 | 1 | 12 288 | Input, eventi, rendering |
| **Storage** | 1 s | 2 | 0 | 6 144 | Scrittura ritardata, flush di sicurezza |
| **WiFi** | 100 ms | 1 | 0 | 5 120 | Macchina a stati radio, NTP |
| **Monitor** | 1 s | 1 | 0 | 3 584 | Memoria, stack, allarmi |
| **Console** | 50 ms | 1 | 0 | 5 120 | Console USB CDC |

Ogni ciclo usa `vTaskDelayUntil`: un'iterazione lenta non sposta le
successive. `delay()` non compare nel funzionamento normale. L'IMU ha la
priorità più alta perché è l'unico task che perde informazione se salta un
ciclo; l'interfaccia è bassa apposta: un frame perso non si vede, un fix perso sì.

## Concorrenza

- **SystemState**: un mutex tenuto solo per copiare una struct, mai mentre si
  disegna o si usa una periferica; nessun percorso prende un secondo lock,
  quindi il deadlock è strutturalmente impossibile. Una `publish()` senza lock
  entro 50 ms **scarta** il dato; una `read()` fallita restituisce una struct
  con `valid = false`.
- **Bus I²C**: BME280 (2 Hz) e MPU6050 (100 Hz) sono letti da due task;
  `hw::I2CBus` tiene il mutex per l'intera transazione.
- **Filesystem**: `StorageManager::Lock` attorno a ogni accesso, timeout 3 s.

## Memoria

Il framebuffer 80×160 RGB565 (25 600 byte) sta in SRAM interna perché il DMA
SPI non legge dalla PSRAM. La PSRAM, se disponibile, ospita i buffer del
navigatore; senza PSRAM (la build attuale, vedi
[Compilare e caricare](03-compilare-e-caricare.md#modalità-flash-e-psram)) il
navigatore scende a 512 punti e lo dichiara.

Misurato con la build attuale:

```
RAM   : 112 044 B su 327 680 (34,2 %)
Flash : 1 720 369 B dello slot OTA da 4 MB (41,0 %)
```

## Sensor fusion

Ingressi: accelerometro e giroscopio a 3 assi, course GPS. **Nessun
magnetometro.** Rollio e beccheggio sono osservabili (la gravità dà un
riferimento verticale); l'imbardata no, e il giroscopio deriva di qualche grado
al minuto.

1. Un filtro **Mahony** mantiene l'assetto.
2. La correzione dell'accelerometro si applica **solo se |a| è entro 0,25 g da 1 g**.
3. L'heading avanza per **delta dell'imbardata del quaternione**, non integrando
   `gz` grezzo: inclinare il dispositivo non ruota la mappa.
4. Il **course GPS** corregge l'heading solo con fix e course validi, velocità
   ≥ 1,2 m/s, fix recente e HDOP entro soglia; servono tre fix qualificati
   consecutivi.
5. Il course è **mediato** (α = 0,35).
6. Dopo l'aggancio si corregge il **6 % dell'errore** per aggiornamento.
7. Fermandosi, l'ultimo heading viene **congelato**.
8. Dopo 25 s senza correzione l'heading diventa **Stale** e l'interfaccia lo dice.

L'angolo disegnato passa da `smoothAngleTowards`: zona morta 2°, limite
120 °/s, interpolazione α = 0,25. Il passaggio 359° → 0° è gestito da
`angleDifference` (+1, non −359), coperto da test.

## Navigazione di ritorno

1. La traccia è caricata in un array **in ordine di marcia**; il verso
   contrario si ottiene invertendo l'array una volta.
2. Ogni aggiornamento cerca il segmento più vicino in una **finestra di ±120
   punti**, che evita anche i salti sul ramo sbagliato di una traccia che si incrocia.
3. L'obiettivo è un punto **25 m più avanti**.
4. L'indice obiettivo è **monotono**, salvo regressioni oltre soglia + isteresi.
5. Fuori traccia: allarme a 30 m, rientro a 20 m.
6. Un fix non valido **congela la soluzione**.

## Interfaccia

- **Rendering a dirty flag**: il task UI si sveglia fino a 30 volte al secondo
  ma ridisegna solo se la schermata è sporca.
- **Doppio buffer**: le schermate disegnano su un canvas off-screen e
  `present()` lo invia con un unico trasferimento DMA.
- **Layout a 80 pixel**: il font 6×8 contiene 12 caratteri nei 74 pixel utili;
  `widgets::fitText()` tronca con un punto finale.

## Estendere il firmware

**Aggiungere una schermata**: valore in `ui::ScreenId` e nome in
`screenName()`; derivare da `ui::Screen` implementando `id()`, `title()`,
`draw()`; istanza statica in `AppController.cpp` registrata in `initScreens()`;
una riga in `kEntries` di `HomeScreen.cpp` per mostrarla nella Home.

**Aggiungere un sensore**: manager in `src/sensors/` con `begin()`, `read()` e
uno stato; struct in `SensorSnapshot.h`; publish/read in `SystemState` e flag
in `SystemState::Capabilities`; lettura dal task giusto in `AppController`.

**Aggiungere un'impostazione**: campo **in coda** a `storage::Settings` (l'ordine
fa parte del formato su disco); incrementare `config::SETTINGS_VERSION`; voce,
etichetta, testo e logica di `adjust()` in `SettingsScreen`.

Avanti: [Test e verifica](10-test-e-verifica.md).
