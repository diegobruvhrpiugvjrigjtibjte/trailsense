# 1. Panoramica

[Indice della documentazione](../README.md) · [English](../en/01-overview.md) · **Italiano**

TrailSense è il firmware di uno strumento tascabile da escursionismo basato su
**ESP32-S3 N16R8**, con display IPS da 0,96" 80×160, ricevitore GPS, sensore
ambientale BME280 e sensore inerziale MPU6050. Registra percorsi GPS, ti
riporta indietro lungo una traccia già percorsa, misura come cambia la
pressione con la quota e registra temperatura, umidità e pressione.

È scritto in C++17 sul framework Arduino con task FreeRTOS nativi, e segue una
regola: **quando un valore non è affidabile, il dispositivo lo dice invece di
mostrare un numero verosimile.**

## Cosa fa

| Funzione | Descrizione | Guida |
|---|---|---|
| **Registra percorso** | Registrazione GPS adattiva con mappa dal vivo, waypoint, pausa/ripresa e recupero dopo un blackout | [Guida utente](04-guida-utente.md#registrare-un-percorso) |
| **Ritorno** | Segue una traccia registrata in avanti o al contrario, con freccia e distanza | [Guida utente](04-guida-utente.md#tornare-indietro) |
| **Esperimento pressione** | Misure mediate, calibrazione della quota, grafico pressione/quota e regressione lineare | [Guida utente](04-guida-utente.md#lesperimento-pressionequota) |
| **Ambiente** | Temperatura, umidità e pressione con storico, minimi, massimi, medie e registrazione | [Guida utente](04-guida-utente.md#ambiente) |
| **Posizione** | Tutti i campi GPS su due pagine | [Guida utente](04-guida-utente.md#posizione-e-velocità) |
| **Velocità** | Tachimetro con statistiche, visibile anche sul browser del telefono | [Wi-Fi e web](05-wifi-e-web.md) |
| **Sensori** | Vista diagnostica in tempo reale di tutto l'hardware | [Guida utente](04-guida-utente.md#diagnostica) |
| **Calibrazione** | Verifica degli assi IMU, bias di giroscopio e accelerometro, riferimento barometrico | [Guida utente](04-guida-utente.md#calibrazione) |
| **Diagnostica** | Inventario hardware, memoria, stack dei task, self-test | [Guida utente](04-guida-utente.md#diagnostica) |
| **Wi-Fi** | Scansione, connessione, salvataggio credenziali, ora NTP | [Wi-Fi e web](05-wifi-e-web.md) |
| **Hotspot per il telefono** | Il dispositivo diventa un access point con una tastiera di testo e una pagina velocità | [Wi-Fi e web](05-wifi-e-web.md#lhotspot-del-dispositivo) |
| **Bluetooth LE** | Un'app sul telefono come sesto ingresso: pulsanti, testo, percorsi, script | [Bluetooth e app Android](06-bluetooth-e-app-android.md) |
| **Script** | Un piccolo linguaggio isolato per disegnare letture personalizzate senza ricompilare | [Scripting](07-scripting.md) |
| **Impostazioni** | 20 parametri modificati sul posto, scritti in flash con ritardo | [Guida utente](04-guida-utente.md#impostazioni) |
| **Esportazione** | Percorsi ed esperimenti in CSV dalla console USB | [Console USB e dati](08-console-usb-e-dati.md) |

## Cosa NON fa, dichiarato esplicitamente

Non sono limiti nascosti: sono conseguenze dirette dell'hardware.

1. **Non è una bussola.** L'MPU6050 ha accelerometro e giroscopio ma **nessun
   magnetometro**. Da fermo il dispositivo non può sapere in che direzione sei
   girato. Rollio e beccheggio sono sempre affidabili; l'imbardata è relativa e
   deriva. La direzione assoluta arriva dal *course over ground* del GPS ed è
   usabile **solo mentre cammini** (oltre circa 1,2 m/s). Quando non è
   affidabile il firmware lo dichiara e non disegna la freccia.
2. **Non ha cartografia.** Niente strade né sentieri. Il ritorno segue una linea
   che hai percorso **tu**. Se esci dalla traccia ti riporta al punto più vicino
   di quella traccia; non inventa scorciatoie.
3. **Il livello della batteria richiede un circuito in più.** Senza il partitore
   opzionale descritto in [Hardware e collegamenti](02-hardware-e-collegamenti.md#partitore-batteria-opzionale)
   il livello **non viene mostrato** (`BAT --`). Nessuna percentuale inventata.
4. **Non è uno strumento di sicurezza certificato.** Vedi
   [Problemi, FAQ e sicurezza](12-problemi-faq.md#avvertenza-di-sicurezza).
5. **Le credenziali Wi-Fi in NVS non sono cifrate.** Chi ha accesso fisico e un
   lettore di flash può recuperarle.

## Il progetto in breve

```
Versione firmware : 1.0.0
Scheda            : ESP32-S3 N16R8 (compatibile ESP32-S3-DevKitC-1)
Framework         : Arduino ESP32 (espressif32 @ 6.9.0) + FreeRTOS nativo
Display           : IPS 0,96" 80x160, ST7735S, SPI a 40 MHz con DMA
Sensori           : GPS u-blox NEO-6M, Bosch BME280 (o BMP280), InvenSense MPU6050
Sorgenti          : 131 file C++ in src/
Test su PC        : 84 casi in 5 suite, tutti superati
App               : TrailSense Remote (Android, Kotlin + Jetpack Compose, BLE)
Simulatore        : simulatore del pannello 80x160 nel browser (Next.js)
```

## Struttura del repository

```
TrailSense.ino        punto di ingresso per Arduino IDE (quello vero è src/main.cpp)
platformio.ini        ambienti: trailsense (scheda) e native (test su PC)
partitions.csv        16 MB: due slot OTA da 4 MB, coredump, LittleFS
src/                  sorgenti del firmware (vedi Architettura)
test/                 test unitari su PC (Unity), senza hardware
data/                 contenuto dell'immagine LittleFS (quasi vuota apposta)
scripts/              esempi di script per la schermata Script
simulator/            simulatore del display nel browser
remote-app/           app Android di supporto (telecomando BLE)
docs/                 questa documentazione, in inglese e italiano
```

## Da dove continuare

- Vuoi costruirlo? Parti da [Hardware e collegamenti](02-hardware-e-collegamenti.md).
- Già cablato? Vai a [Compilare e caricare](03-compilare-e-caricare.md).
- Solo curiosità? Apri il [simulatore del display](https://trailsense.vaultsemplice.com/simulator/).
