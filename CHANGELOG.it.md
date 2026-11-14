# Changelog

Il formato segue [Keep a Changelog](https://keepachangelog.com/it/1.1.0/).
Il progetto usa il [versionamento semantico](https://semver.org/lang/it/).

---

## [1.0.0] — 2026-07-27

Prima versione completa. Il firmware compila senza errori né warning, supera
64 test unitari su host e passa l'analisi statica senza rilievi di severità
alta o media. **Non è ancora stato provato su hardware reale** — vedi
[VERIFICATION_REPORT.md](VERIFICATION_REPORT.md).

### Aggiunto

**Piattaforma**
- Target ESP32-S3 N16R8 con PSRAM ottale (`memory_type = qio_opi`)
- Tabella delle partizioni per 16 MB: due slot OTA da 4 MB, coredump da 64 KB,
  LittleFS da 7,875 MB
- Dieci task FreeRTOS con pinning esplicito, priorità motivate e
  `vTaskDelayUntil` ovunque
- `BoardConfig.h` come unica sorgente di verità per i GPIO, con l'elenco dei
  pin vietati sulla variante R8

**Sensori**
- Driver BME280/BMP280 scritto contro il datasheet Bosch: sondaggio di entrambi
  gli indirizzi, riconoscimento del chip ID, compensazione a virgola fissa,
  gate di plausibilità, offset temperatura configurabile
- Driver MPU6050 con verifica WHO_AM_I, interrupt data-ready opzionale,
  rimappatura degli assi configurabile fra otto montaggi, calibrazione non
  bloccante con gate di movimento e salvataggio dei bias in NVS
- Filtro di fusione Mahony 6DoF con heading disciplinato dal course GPS

**GPS**
- Lettura NMEA non bloccante con TinyGPSPlus e campi custom GGA/GSA
- Validazione del fix su cinque criteri, incluso il rifiuto dei salti
  fisicamente impossibili
- Configurazione UBX del rate applicata **solo se il modulo la conferma**

**Navigazione**
- Registrazione adattiva con quattro trigger indipendenti e soppressione dei
  punti da fermo
- Buffering a 10 punti con CRC accumulato in scrittura
- Recupero automatico al boot dei file interrotti da uno spegnimento
- Track-back in avanti o al contrario con look-ahead, obiettivo monotono,
  rilevamento fuori-traccia con isteresi

**Archiviazione**
- Formato binario `.tsk` versionato: header da 96 B, record da 44 B, doppio CRC
- Formato `.tse` per gli esperimenti: header da 64 B, misure da 64 B
- Scrittura ritardata delle impostazioni con confronto byte a byte
- Mount senza formattazione automatica

**Interfaccia**
- 15 schermate progettate specificamente per 80×160 pixel
- Tastiera virtuale riutilizzabile a quattro pagine
- Tre temi, incluso un tema notte a dominante rossa
- Rendering pilotato da dirty flag, doppio buffering, transizioni animate

**Esperimento pressione**
- Sessioni con misure mediate su finestra di 5 s e deviazione standard mostrata
- Due modi di calibrazione della quota: automatico da GPS e QNH manuale
- Grafico pressione/quota con retta di regressione e coefficiente di
  correlazione

**Rete e dati**
- Wi-Fi asincrono con credenziali in NVS, mai esposte in log o interfaccia
- Sincronizzazione NTP con precedenza NTP > GPS > manuale
- Console USB CDC con 13 comandi, export CSV in streaming

**Test**
- 64 casi su 4 suite, tutti eseguibili su host senza hardware

### Note di progettazione

- Il framebuffer sta in SRAM interna e non in PSRAM: il DMA SPI non può leggere
  dalla PSRAM, quindi un canvas lì richiederebbe un bounce buffer per ogni frame
- L'heading assoluto avanza per delta dell'imbardata del quaternione, non
  integrando `gz` grezzo: è ciò che tiene ferma la mappa quando il dispositivo
  viene inclinato
- Nessuna percentuale di batteria viene mostrata perché sul prototipo non esiste
  un circuito di misura

### Limitazioni note

- Nessun magnetometro: da fermo la direzione non è determinabile e il firmware
  lo dichiara invece di stimarla
- Le credenziali Wi-Fi in NVS non sono cifrate
- Il download via pagina web e la modalità USB Mass Storage non sono
  implementati: l'export avviene via console USB CDC
- Nessun deep sleep durante la registrazione
