# 10. Test e verifica

[Indice della documentazione](../README.md) · [English](../en/10-testing-and-verification.md) · **Italiano**

## Stato attuale

| Verifica | Comando | Esito |
|---|---|---|
| Compilazione firmware | `pio run -e trailsense` | **Superata**: RAM 34,2 %, flash 41,0 % dello slot OTA |
| Test su PC | `pio test -e native` | **Superati**: 84 casi su 84 in 5 suite |
| Analisi statica | `pio check -e trailsense --skip-packages` | cppcheck, 0 rilievi alti e 0 medi alla release 1.0.0 |
| Hardware reale | manuale | Avvio e LittleFS verificati sulla scheda di sviluppo (riavvii puliti ripetuti, vedi le note in `platformio.ini`); esegui i controlli al banco qui sotto sul tuo esemplare |

## Test su PC

Nell'ambiente `native` vengono compilati solo i moduli indipendenti
dall'hardware (C++17 puro, niente `Arduino.h` né FreeRTOS).

| Suite | Cosa copre |
|---|---|
| `test_barometric_math` | Pressione ↔ quota, riduzione al livello del mare, regressione |
| `test_crc` | CRC-32 su vettori noti, aggiornamento incrementale |
| `test_navigation_math` | Distanze, rotte, giro dell'angolo, proiezioni, look-ahead, semplificazione |
| `test_script` | Lexer, parser e interprete: precedenze, variabili, stringhe, `if`/`while`, funzioni host, ogni classe di errore, budget di passi, profondità |
| `test_track_format` | Offset delle struct, andata e ritorno, coordinate negative, angoli, saturazione, valori non finiti, CRC dell'header, recupero di file troncati |

```bash
pio test -e native
```

Serve un compilatore C++17 sul PC. Su Windows va bene MinGW-w64 (per esempio
WinLibs) nel PATH.

## Controlli al banco sull'hardware

Prima di fidarti del dispositivo all'aperto:

1. Ogni riga di **Diagnostica → Hardware** è OK.
2. La scansione I²C mostra BME280 e MPU6050.
3. Test schermo: colori e offset corretti.
4. Test pulsanti: tutti e cinque.
5. Assi IMU e orientamento (Calibrazione → Assi).
6. Fix GPS all'aperto, satelliti in aumento nella barra di stato.
7. Registra un percorso breve, togli l'alimentazione a metà, riaccendi: il
   percorso deve comparire con `!` (recuperato).
8. Esporta un percorso via USB e apri il CSV.
9. Avvia l'hotspot e apri `192.168.4.1` dal telefono.
10. Collega TrailSense Remote e premi ogni pulsante.

Avanti: [Simulatore del display](11-simulatore-display.md).
