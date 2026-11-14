Contenuto di questa cartella
============================

Questa cartella viene caricata su LittleFS con:

    pio run -e trailsense -t uploadfs

Al momento e' intenzionalmente quasi vuota: il firmware non ha bisogno di
asset esterni.

- I font sono quelli integrati in LovyanGFX, quindi vivono in flash con il
  codice. E' una scelta deliberata: il messaggio di errore che dice
  "LittleFS non montato" deve restare leggibile anche quando LittleFS non e'
  montato, e un font caricato dal filesystem non lo sarebbe.

- Le icone sono disegnate con primitive vettoriali (src/display/Icons.cpp).
  Alle dimensioni usate qui il codice di disegno occupa meno dei dati dei
  pixel, e le icone si ricolorano con il tema senza una seconda copia.

Le directory di lavoro (/tracks, /exp, /envlog) vengono create dal firmware
al primo avvio; non serve caricarle da qui.

Se in futuro aggiungi asset (un font TTF, immagini), mettili qui e ricordati
che 'uploadfs' CANCELLA l'intera partizione, quindi esporta prima i percorsi
salvati con la console USB.
