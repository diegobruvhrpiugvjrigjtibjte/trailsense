# 7. Scripting

[Indice della documentazione](../README.md) · [English](../en/07-scripting.md) · **Italiano**

TrailSense contiene un linguaggio minimo, fatto su misura, per piccole aggiunte
grafiche nella schermata **Script** (icona `</>` nella Home): una lettura
personalizzata, qualche numero, qualche forma. Non sostituisce il firmware, non
compila codice nuovo e non ha librerie esterne. Per quello serve una vera
schermata C++ (vedi [Architettura](09-architettura.md#estendere-il-firmware)).

## Un primo script

```
var t = chip_temp();
var b = battery_pct();
text(2, 18, "Script demo");
setcolor(140, 140, 150);
text(2, 32, "Chip: " + str(t) + " C");
text(2, 44, "Batt: " + str(b) + " %");
setcolor(70, 200, 130);
rect(2, 58, 76, 22);
text(6, 65, "OK se vedi questo");
```

Lo schermo è largo 80 pixel e alto 160; la barra di stato occupa le prime 13
righe. Altri esempi in [`scripts/`](../../scripts).

## Cosa può e non può fare

**Può** disegnare testo, rettangoli, linee e cerchi, e leggere temperatura del
chip, batteria, satelliti, velocità e tempo di accensione. **Non può** cambiare
impostazioni, cancellare percorsi, toccare Wi-Fi o Bluetooth o modificare
qualunque altra cosa.

Assenti apposta, e perché:

| Manca | Perché |
|---|---|
| Funzioni dell'utente, ricorsione | Senza, uno script non può mai far esplodere lo stack del task che lo esegue |
| Scope a blocchi | Una tabella variabili unica per esecuzione è più semplice da scrivere e da leggere |
| Conversione implicita numero↔stringa | `"x" + 1` è un errore, non `"x1"`: `+` fa sempre la stessa cosa |
| Array, strutture dati | Fuori scope per "disegna qualche numero e qualche forma" |
| Stato tra un frame e l'altro | Ogni esecuzione parte da una tabella vuota |

## Grammatica

```
program    := statement*
statement  := varDecl | assign | ifStmt | whileStmt | exprStmt
varDecl    := "var" IDENT "=" expr ";"
assign     := IDENT "=" expr ";"
ifStmt     := "if" "(" expr ")" block ("else" block)?
whileStmt  := "while" "(" expr ")" block
exprStmt   := expr ";"
block      := "{" statement* "}"

expr       := orExpr
orExpr     := andExpr ("or" andExpr)*
andExpr    := equality ("and" equality)*
equality   := comparison (("==" | "!=") comparison)*
comparison := term (("<" | ">" | "<=" | ">=") term)*
term       := factor (("+" | "-") factor)*
factor     := unary (("*" | "/") unary)*
unary      := ("-" | "not") unary | call
call       := primary ("(" args ")")?
primary    := NUMBER | STRING | "true" | "false" | IDENT | "(" expr ")"
args       := (expr ("," expr)*)?
```

Tipi: `Number` (double), `Bool`, `String`. `+` richiede due numeri o due
stringhe, mai misti. `<`, `<=`, `>`, `>=` richiedono due numeri. `==` e `!=`
confrontano tipi diversi senza errore. Nessuna eccezione C++: ogni passo
restituisce un `Value` che può essere `Error`, controllato e propagato subito.

### Limiti di sicurezza

- **Budget di passi** (predefinito 20 000): esaurito, l'esecuzione si ferma con
  un errore invece di bloccarsi in un `while` infinito.
- **Profondità di annidamento** (predefinita 64): parentesi o operatori unari
  oltre il limite falliscono al parsing.

## Modello di esecuzione

Ogni 200 ms la schermata Script esegue **l'intero script da capo** con una
tabella variabili vuota, e ogni chiamata di disegno dipinge subito sul canvas
di quel frame.

## Funzioni disponibili

| Funzione | Firma | Note |
|---|---|---|
| `text` | `text(x, y, msg)` | Scrive `msg` in `(x, y)`, font piccolo, colore corrente |
| `setcolor` | `setcolor(r, g, b)` | 0–255 ciascuno |
| `rect` | `rect(x, y, w, h)` | Rettangolo vuoto |
| `fillrect` | `fillrect(x, y, w, h)` | Rettangolo pieno |
| `line` | `line(x1, y1, x2, y2)` | |
| `circle` | `circle(x, y, r)` | Vuoto |
| `str` | `str(x)` | Numero/bool → stringa; unico modo per costruire testo da un valore |
| `chip_temp` | `chip_temp()` | °C del chip, non dell'aria |
| `chip_temp_valid` | `chip_temp_valid()` | Bool |
| `battery_pct` | `battery_pct()` | 0–100, o −1 se non misurabile |
| `gps_sats` | `gps_sats()` | Satelliti |
| `gps_valid` | `gps_valid()` | Bool |
| `speed_kmh` | `speed_kmh()` | Dal fix GPS attuale |
| `uptime_s` | `uptime_s()` | Secondi dall'avvio |

Ogni funzione controlla i propri argomenti e restituisce un errore chiaro se
sono sbagliati: mai un crash.

## Caricare uno script

### Dall'app

Apri **Script** in [TrailSense Remote](06-bluetooth-e-app-android.md), scrivi o
carica un esempio, premi **Invia**. Poi premi **OK** sulla schermata Script per
ricaricarlo.

### Via BLE diretto

Scrivi sulla caratteristica SCRIPT `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0005`:

| Comando | Contenuto | Effetto |
|---|---|---|
| `C` | un pezzo | Accoda |
| `E` | l'ultimo pezzo (anche vuoto) | Accoda e salva |
| `R` | niente | Scarta |

Esempio, script di 900 byte con MTU da 500:

```
write(SCRIPT, 'C' + primi 480 byte)
write(SCRIPT, 'E' + restanti 420 byte)   <- salvato qui, 900 byte in tutto
```

Lo script viene salvato come `/script.txt` su LittleFS (massimo 16 KB). Se
manca o non è valido, la schermata mostra una demo integrata.

Limiti noti della v1: nessuna conferma verso il telefono, e una schermata
Script già aperta non si ricarica da sola (premi **OK**).

## Estendere il linguaggio

Il motore sta in `src/script/` (lexer, AST, parser, interprete) e non include
mai header Arduino o FreeRTOS, per questo è testato su PC. I binding stanno in
`src/ui/ScriptScreen.cpp`.

- **Nuova funzione**: `interp_.registerFunction("nome", lambda)` in
  `ScriptScreen::registerHostFunctions()`. Controlla sempre numero e tipo degli
  argomenti (vedi `wantNumbers()`), poi aggiorna la tabella sopra.
- **Nuovo costrutto**: tocca quattro punti che devono restare d'accordo: lexer
  (`TokenType`, parole chiave), AST (`NodeKind`), parser (regola di grammatica,
  da tenere identica in `ScriptParser.h` e in questa pagina) e interprete
  (`execStmt()` o `evalExpr()`, propagando ogni `Error`). Aggiungi un test in
  `test/test_script/` prima di considerarlo finito.

Avanti: [Console USB e dati](08-console-usb-e-dati.md).
