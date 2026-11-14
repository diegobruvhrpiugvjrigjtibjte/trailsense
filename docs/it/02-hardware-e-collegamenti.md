# 2. Hardware e collegamenti

[Indice della documentazione](../README.md) · [English](../en/02-hardware-and-wiring.md) · **Italiano**

Tutti i pin sono definiti in un solo file: [`src/board/BoardConfig.h`](../../src/board/BoardConfig.h).
Se ricabli il dispositivo, modifica **solo** quel file: nessun numero di GPIO
compare altrove nel firmware.

## Componenti

| Q.tà | Componente | Note |
|---|---|---|
| 1 | ESP32-S3-DevKitC-1 con modulo **N16R8** | 16 MB flash, 8 MB PSRAM ottale. Vedi la nota sulla PSRAM in [Compilare e caricare](03-compilare-e-caricare.md#modalità-flash-e-psram) |
| 1 | Display IPS 0,96" 80×160 **ST7735S**, SPI | Il classico modulo a 8 pin (GND, VCC, SCL, SDA, RES, DC, CS, BLK) |
| 1 | Modulo GPS GY-NEO6MV2 (u-blox NEO-6M) | Con antenna ceramica |
| 1 | Breakout GY-BME280 | Va bene anche un BMP280, senza umidità |
| 1 | Breakout GY-521 (MPU6050) | Accelerometro + giroscopio, nessun magnetometro |
| 5 | Pulsanti | Verso massa, senza resistenze |
| 2 | Resistenze 100 kΩ 1 % | Opzionali, partitore batteria |
| 1 | Condensatore 100 nF | Opzionale, partitore batteria |
| | Cavo USB-C, fili, millefori o contenitore | |

## GPIO da NON usare su questo modulo

È la parte che fa fallire la maggior parte dei primi tentativi.

| GPIO | Perché è vietato |
|---|---|
| 26–32 | Flash SPI (SPICS1, SPIHD, SPIWP, SPICS0, SPICLK, SPIQ, SPID) |
| **33–37** | **PSRAM ottale.** Liberi su N16R2/N8R2, **occupati sulla R8**. È l'errore più comune |
| 22–25 | Non esistono sul package ESP32-S3 |
| 0 | Strapping di boot (pulsante BOOT) |
| 3 | Strapping (selezione JTAG), evita partitori resistivi |
| 45 | Strapping (VDD_SPI) |
| 46 | Strapping (messaggi ROM), di fatto solo ingresso |
| 19, 20 | USB nativa D-/D+, riservati alla console CDC |
| 43, 44 | UART0 TX/RX, lasciati liberi come console di soccorso |
| 39–42 | JTAG. Usabili (qui servono ai pulsanti) ma si perde il debug hardware |

## Tabelle dei collegamenti

### Bus I²C, condiviso da BME280 e MPU6050

| Segnale | GPIO ESP32-S3 | Note |
|---|---|---|
| SDA | **8** | 400 kHz |
| SCL | **9** | |
| VCC | 3V3 | **Non 5 V.** I moduli AZDelivery/GY accettano 3,3 V |
| GND | GND | |

Entrambi i breakout hanno già pull-up da 4,7 kΩ. In parallelo fanno circa
2,35 kΩ, ancora perfettamente regolari a 3,3 V e 400 kHz. **Non aggiungere altri pull-up.**

### BME280 (GY-BME280)

| Pin modulo | Va a |
|---|---|
| VIN / VCC | 3V3 |
| GND | GND |
| SCL | GPIO **9** |
| SDA | GPIO **8** |

Il firmware sonda **0x76** e **0x77** e legge il chip ID. Se trova
0x58/0x56/0x57 sa che è un **BMP280** (senza umidità) e lo dichiara: l'umidità
appare come "n.d.", mai come 0 %.

### MPU6050 (GY-521)

| Pin modulo | Va a |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SCL | GPIO **9** |
| SDA | GPIO **8** |
| **INT** | GPIO **2** |
| AD0 | Scollegato (indirizzo 0x68) o a 3V3 (0x69) |
| XCL, XDA | Scollegati |

INT è opzionale ma consigliato. Se non lo colleghi, metti
`MPU_INT_CONNECTED = false` in `BoardConfig.h`: il task IMU passa al polling a
frequenza fissa.

### Display IPS 0,96" 80×160 (ST7735S)

> **Le scritte "SCL" e "SDA" su questo modulo NON sono un bus I²C.**
> Sono il clock e il dato SPI.

| Pin modulo | Va a | Significato reale |
|---|---|---|
| GND | GND | |
| VCC | 3V3 | |
| **SCL** | GPIO **12** | SPI **SCLK** |
| **SDA** | GPIO **11** | SPI **MOSI** |
| RES | GPIO **14** | Reset hardware |
| DC | GPIO **13** | Data/Command |
| CS | GPIO **10** | Chip select |
| BLK | GPIO **21** | Retroilluminazione, PWM LEDC |

GPIO 10–13 sono i pin **IO_MUX di SPI2 (FSPI)**: LovyanGFX può pilotare il bus a
40 MHz con DMA. Passando dalla GPIO matrix il clock utilizzabile scenderebbe
parecchio. Il pannello è di sola scrittura: MISO non è collegato.

### GPS GY-NEO6MV2 (u-blox NEO-6M)

Collegamento incrociato: l'RX dell'ESP32 ascolta il TX del GPS.

| Pin modulo | Va a |
|---|---|
| VCC | 3V3 o 5 V (il modulo ha il suo regolatore, controlla la tua scheda) |
| GND | GND |
| **TX** | GPIO **47** (RX dell'ESP32) |
| **RX** | GPIO **48** (TX dell'ESP32) |

9600 baud su UART1. L'antenna va rivolta al cielo e tenuta lontana dal display
e dai regolatori switching, le due fonti di disturbo che più peggiorano il fix.
Su alcuni cloni il GPIO 48 pilota anche il LED RGB di bordo: lo vedrai
lampeggiare col traffico del GPS, è solo estetico.

### Pulsanti, cinque, verso massa

Un capo al GPIO, l'altro a **GND**. Niente resistenze o condensatori esterni:
pull-up interni attivi e debounce software.

| Pulsante | GPIO | Funzione |
|---|---|---|
| SU | **38** | Su / aumenta (auto-ripetizione) |
| GIÙ | **39** | Giù / diminuisce (auto-ripetizione) |
| SINISTRA | **40** | Indietro / annulla; **premuto a lungo = Home** |
| DESTRA | **41** | Pagina successiva / azioni |
| OK | **42** | Conferma / seleziona; **premuto a lungo = azione contestuale** |

GPIO 39–42 sono anche i pin JTAG: usandoli si rinuncia al debug hardware, che
in questo progetto non serve. GPIO 38 non ha ADC, va bene per un pulsante.

Con queste assegnazioni **non resta nessun GPIO libero**. Per aggiungere altro
bisogna spostare una delle funzioni sopra.

### Partitore batteria (opzionale)

Il firmware è compilato con `TS_ENABLE_BATTERY_MONITOR=1` e legge un partitore
su GPIO 1. **Senza partitore non succede niente di grave**: le letture escono
dai limiti di plausibilità (`BATTERY_MIN_VALID_V` / `BATTERY_MAX_VALID_V` in
`Config.h`) e lo stato resta `BAT --`.

```
BAT+ ──[ 100 kΩ 1% ]──┬── GPIO 1  (ADC1_CH0)
                      │
                     ═╪═ 100 nF
                      │
GND ──[ 100 kΩ 1% ]───┴── GND
```

GPIO 1 è su **ADC1**, che funziona anche col Wi-Fi acceso (ADC2 no). Con
resistenze al 5 % misurale e correggi `BATTERY_DIVIDER_RATIO` in
`BoardConfig.h`. Per disattivare: compila con `-DTS_ENABLE_BATTERY_MONITOR=0`
oppure spegni la lettura da **Impostazioni → Sensori → Batteria**.

## Mappa dei pin

| GPIO | Funzione | | GPIO | Funzione |
|---|---|---|---|---|
| 1 | ADC batteria (opzionale) | | 21 | Retroilluminazione |
| 2 | INT MPU6050 | | 38 | Pulsante SU |
| 8 | I²C SDA | | 39 | Pulsante GIÙ |
| 9 | I²C SCL | | 40 | Pulsante SINISTRA |
| 10 | Display CS | | 41 | Pulsante DESTRA |
| 11 | Display MOSI ("SDA") | | 42 | Pulsante OK |
| 12 | Display SCLK ("SCL") | | 47 | GPS TX → RX ESP |
| 13 | Display DC | | 48 | GPS RX ← TX ESP |
| 14 | Display RST | | 19/20 | Console USB |

Avanti: [Compilare e caricare](03-compilare-e-caricare.md).
