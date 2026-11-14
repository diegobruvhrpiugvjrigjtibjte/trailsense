# 8. Console USB e dati

[Indice della documentazione](../README.md) · [English](../en/08-usb-console-and-data.md) · **Italiano**

## Aprire la console

1. Collega il dispositivo con un cavo USB dati.
2. Apri un terminale seriale qualsiasi: `pio device monitor`, PuTTY, `screen`,
   il monitor seriale di Arduino. La velocità è irrilevante: è USB CDC.
3. Digita `help`.

## Comandi

| Comando | Effetto |
|---|---|
| `help` | Elenco dei comandi |
| `list tracks` | Percorsi con id, nome, punti, distanza |
| `track info <id>` | Tutti i dettagli di un percorso |
| `verify track <id>` | Controllo integrità CRC |
| `export track <id>` | **Esporta in CSV** |
| `delete track <id>` | Elimina un percorso |
| `list experiments` | Elenco degli esperimenti di pressione |
| `export experiment <id>` | Esporta un esperimento in CSV |
| `system info` | Hardware, memoria, firmware |
| `diag` | Diagnostica completa |
| `status` | Stato attuale in poche righe |
| `log` | Ultime righe di log |
| `reboot` | Riavvia |

**Per salvare un CSV:** avvia la cattura su file del terminale, poi
`export track <id>`. Il risultato si incolla in un foglio di calcolo.
L'esportazione è rifiutata durante una registrazione.

## File sul dispositivo

| Percorso | Contenuto |
|---|---|
| `/tracks/<id>.tsk` | Percorsi registrati, binari |
| `/exp/` | Esperimenti di pressione |
| `/envlog/` | Sessioni di registrazione ambiente |
| `/script.txt` | Script utente |
| NVS | Impostazioni, credenziali Wi-Fi, bias IMU |

## Formato dei percorsi

```
/tracks/<id>.tsk
┌──────────────────────────────────┐
│ TrackHeader            96 byte   │
├──────────────────────────────────┤
│ TrackPointRecord   ×N  44 byte   │
└──────────────────────────────────┘
```

Un'ora di cammino a circa 1 Hz sono circa 3 600 punti = 158 KB; lo stesso dato
in JSON supererebbe 1 MB, per questo il formato è binario.

Le struct sono disposte a mano perché l'allineamento naturale non aggiunga
**nessun** padding, verificato da `static_assert`. Il layout è identico su ESP32
e PC senza `__attribute__((packed))`; entrambi sono little-endian, quindi un
`.tsk` copiato sul PC si legge direttamente.

### Campi e scale

| Campo | Tipo | Scala | Risoluzione |
|---|---|---|---|
| latitudine, longitudine | int32 | ×1e7 | ~1,1 cm |
| pressione | uint32 | ×100 | 0,01 Pa |
| distanza cumulativa | uint32 | ×10 | 1 dm |
| quota GPS / barometrica | int16 | ×1 | 1 m |
| velocità | uint16 | ×100 | 1 cm/s |
| course, heading | uint16 | ×10 | 0,1° |
| temperatura | int16 | ×100 | 0,01 °C |
| umidità | uint16 | ×100 | 0,01 % |
| roll, pitch | int16 | ×100 | 0,01° |
| HDOP | uint8 | ×10 | 0,1 (satura a 25,5) |

Le conversioni **saturano invece di andare a capo**: una quota spuria di
40 000 m diventa 32 767, non −25 536.

### Integrità e recupero

- `headerCrc32` copre l'header; `payloadCrc32` copre tutti i record.
- Una registrazione in corso ha stato **Incomplete** e CRC del payload 0.
- Il CRC è accumulato mentre si scrive, quindi chiudere il file non richiede
  di rileggerlo.
- All'avvio `recoverIncompleteTracks()` tronca ogni file Incomplete a record
  interi, ricalcola statistiche e CRC e lo marca **Recovered**. Un file
  interrotto prima del primo punto viene rimosso; tutto il resto è conservato.

## Usura della flash

| Meccanismo | Dove |
|---|---|
| Scrittura ritardata di 3 s | `SettingsStorage`: tenere premuto un cursore produce **una** scrittura |
| Confronto byte a byte prima di scrivere | `SettingsStorage::save()` |
| Scrittura atomica con file temporaneo + rename | `SettingsStorage` |
| Buffer di 10 punti / 15 s | `TrackRecorder` |
| Rifiuto di partire sotto 128 KB liberi | `TrackStorage::createTrack()` |
| Riserva di 64 KB mai allocabile | `StorageManager`: LittleFS ha bisogno di blocchi liberi |

Avanti: [Architettura](09-architettura.md).
