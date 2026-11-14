# 12. Problemi, FAQ e sicurezza

[Indice della documentazione](../README.md) · [English](../en/12-troubleshooting-faq.md) · **Italiano**

## Risoluzione dei problemi

| Sintomo | Causa probabile e soluzione |
|---|---|
| Schermo nero all'avvio | Cablaggio display. "SCL" del modulo → GPIO 12 e "SDA" → GPIO 11: sono SPI, non I²C |
| Immagine spostata, banda colorata sul bordo | `PANEL_OFFSET_X` / `PANEL_OFFSET_Y` in `BoardConfig.h` |
| Rosso e blu invertiti | `PANEL_RGB_ORDER_BGR` in `BoardConfig.h` |
| Sensori non trovati | Alimentazione 3,3 V, SDA/SCL non invertiti, GND in comune |
| GPS sempre in ricerca | Antenna verso il cielo, all'aperto; il TX del GPS va su GPIO 47 |
| Umidità sempre "n.d." | Hai un BMP280, non un BME280: non ha il sensore di umidità |
| Niente freccia nel Ritorno | Normale da fermo. Cammina qualche metro |
| La mappa non ruota | Normale: Nord in alto è il modo predefinito e più affidabile |
| Un pulsante non risponde | Diagnostica → Test → Test pulsanti |
| Percorso con `!` nella lista | Recuperato dopo uno spegnimento improvviso; i dati fino a quel momento ci sono |
| `fatal error: TinyGPS++.h: No such file` | TinyGPSPlus 1.1.0 ha rinominato l'header. Lasciala fissata a `@1.0.3` in `platformio.ini` |
| Riavvii continui o "Corrupted dir pair" su LittleFS | Usa le impostazioni flash DIO / senza PSRAM di `platformio.ini` |
| La scheda non viene vista per caricare | Usa un cavo dati; tieni BOOT, premi RESET, rilascia BOOT |
| Il telefono non apre `192.168.4.1` | Spegni i dati mobili mentre sei collegato a `TrailSense`, o scegli "resta connesso senza internet" |
| L'app non trova il dispositivo | Concedi il permesso "Dispositivi nelle vicinanze"/posizione e accendi il Bluetooth |

## Domande frequenti

**Posso usarlo come bussola?**
No. Non c'è un magnetometro: la direzione arriva solo dal movimento GPS.

**Ha le mappe?**
No. Registra e segue i tuoi percorsi.

**Quanto dura la batteria?**
Dipende dall'alimentazione, dalla luminosità e dall'uso del Wi-Fi. Il firmware
non la stima. Spegnere il Wi-Fi durante la registrazione (predefinito) fa
risparmiare circa 80 mA.

**Posso usare un altro ESP32?**
Il codice è per ESP32-S3. Altre schede S3 funzionano adattando `BoardConfig.h`
e rispettando i [GPIO vietati](02-hardware-e-collegamenti.md#gpio-da-non-usare-su-questo-modulo).

**Posso usare un altro display?**
Sì, con un po' di lavoro: `src/display/LGFX_Config.h` configura LovyanGFX, ma
tutta l'interfaccia è disegnata per 80×160.

**Come porto i percorsi sul computer?**
Console USB: `export track <id>` produce un CSV. Vedi [Console USB e dati](08-console-usb-e-dati.md).

**Posso aggiungere una schermata senza ricompilare?**
Per piccole letture sì: [Scripting](07-scripting.md). Per il resto serve una
schermata C++.

**È sicuro tenerci la password del Wi-Fi?**
È salvata in chiaro nella flash. Usa una rete che non ti preoccupa esporre a
chi ha accesso fisico al dispositivo.

## Avvertenza di sicurezza

> **Questo dispositivo è un prototipo sperimentale e non sostituisce una mappa,
> una bussola, un GPS certificato o le normali precauzioni di sicurezza.**

In montagna porta sempre mappa e bussola, dì a qualcuno dove vai e non
affidarti a un solo strumento elettronico. Il dispositivo può scaricarsi,
perdere il fix sotto le rocce o nel bosco fitto, o guastarsi. In particolare:

- **Da fermo non sa dove sei girato.**
- **Non conosce i sentieri.** Sa solo dove sei già passato.

Il software è distribuito con licenza MIT, senza alcuna garanzia.

[Torna all'indice della documentazione](../README.md)
