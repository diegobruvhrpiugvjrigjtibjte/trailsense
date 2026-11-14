# 7. Scripting

[Documentation index](../README.md) · **English** · [Italiano](../it/07-scripting.md)

TrailSense contains a minimal, purpose-built language for small graphic
additions on the **Script** screen (the `</>` icon on Home): a custom read-out,
a few numbers, a few shapes. It does not replace the firmware, cannot compile
new code and has no external libraries. If you need any of those, write a real
C++ screen (see [Architecture](09-architecture.md#extending-the-firmware)).

## A first script

```
var t = chip_temp();
var b = battery_pct();
text(2, 18, "Script demo");
setcolor(140, 140, 150);
text(2, 32, "Chip: " + str(t) + " C");
text(2, 44, "Batt: " + str(b) + " %");
setcolor(70, 200, 130);
rect(2, 58, 76, 22);
text(6, 65, "OK if you see this");
```

The screen is 80 pixels wide and 160 high; the status bar takes the top 13
rows. More examples are in [`scripts/`](../../scripts).

## What a script can and cannot do

It **can** draw text, rectangles, lines and circles, and read chip temperature,
battery, GPS satellites, speed and uptime. It **cannot** change settings,
delete tracks, touch Wi-Fi or Bluetooth, or modify anything else on the device.

Deliberately missing, and why:

| Missing | Why |
|---|---|
| User-defined functions, recursion | Without them a script can never overflow the stack of the task running it |
| Block scoping | One flat variable table per run is simpler to implement and to read |
| Implicit number↔string conversion | `"x" + 1` is an error, not `"x1"`: `+` always means the same thing |
| Arrays, data structures | Out of scope for "draw a few numbers and shapes" |
| State between frames | Every run starts from an empty variable table |

## Grammar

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

Types: `Number` (double), `Bool`, `String`. `+` needs two numbers or two
strings, never mixed. `<`, `<=`, `>`, `>=` need two numbers. `==` and `!=`
compare across types without error (different types are simply never equal).
There are no C++ exceptions in the module: every evaluation step returns a
`Value` that can be an `Error`, checked and propagated immediately.

### Safety limits

- **Step budget** (default 20 000): every executed statement spends one step;
  when it runs out, execution stops with an error instead of hanging in an
  endless `while`.
- **Nesting depth** (default 64): deeper parentheses or unary operators fail at
  parse time instead of exhausting the parser stack.

## Execution model

Every 200 ms the Script screen runs **the whole script from the top** with an
empty variable table, and every drawing call paints immediately on this
frame's canvas. Nothing survives from one frame to the next.

## Host functions

| Function | Signature | Notes |
|---|---|---|
| `text` | `text(x, y, msg)` | Draws `msg` at `(x, y)`, tiny font, current colour |
| `setcolor` | `setcolor(r, g, b)` | 0–255 each; used by later drawing calls |
| `rect` | `rect(x, y, w, h)` | Outline rectangle |
| `fillrect` | `fillrect(x, y, w, h)` | Filled rectangle |
| `line` | `line(x1, y1, x2, y2)` | |
| `circle` | `circle(x, y, r)` | Outline |
| `str` | `str(x)` | Number/bool → string; the only way to build text from a value |
| `chip_temp` | `chip_temp()` | °C of the chip die, not of the air |
| `chip_temp_valid` | `chip_temp_valid()` | Bool |
| `battery_pct` | `battery_pct()` | 0–100, or −1 when not measurable |
| `gps_sats` | `gps_sats()` | Satellites in use |
| `gps_valid` | `gps_valid()` | Bool |
| `speed_kmh` | `speed_kmh()` | From the current GPS fix |
| `uptime_s` | `uptime_s()` | Seconds since boot |

Every function validates its arguments and returns a clear error when they are
wrong: never a crash.

## Uploading a script

### From the phone app

Open **Script** in [TrailSense Remote](06-bluetooth-and-android-app.md), write
or load an example, tap **Send**. Then press **OK** on the Script screen to
reload.

### Over raw BLE

Write to the SCRIPT characteristic `c6f2b900-3b7e-4a1a-9c1e-8f6a2b6a0005`:

| Command | Payload | Effect |
|---|---|---|
| `C` | a piece | Append to the upload buffer |
| `E` | the last piece (may be empty) | Append and save |
| `R` | none | Discard the buffer |

Example, a 900-byte script with a 500-byte MTU:

```
write(SCRIPT, 'C' + first 480 bytes)
write(SCRIPT, 'E' + remaining 420 bytes)   <- saved here, 900 bytes total
```

The script is stored as `/script.txt` on LittleFS (limit 16 KB). If it is
missing or does not parse, the screen shows a built-in demo instead of an empty
screen.

Known gaps in v1: the device does not confirm the upload to the phone, and an
already open Script screen does not reload by itself (press **OK**).

## Extending the language

The engine lives in `src/script/` (lexer, AST, parser, tree-walking
interpreter) and never includes Arduino or FreeRTOS headers, which is why it is
tested on the host. Bindings live in `src/ui/ScriptScreen.cpp`.

- **New host function**: `interp_.registerFunction("name", lambda)` in
  `ScriptScreen::registerHostFunctions()`. Always validate argument count and
  types first (see `wantNumbers()`), then update the table above.
- **New language construct**: touches four places that must agree: the lexer
  (`TokenType`, keywords), the AST (`NodeKind`), the parser (grammar rule, keep
  the grammar in `ScriptParser.h` and in this page identical) and the
  interpreter (`execStmt()` or `evalExpr()`, propagating every `Error`). Add a
  test in `test/test_script/` before calling it done.

Next: [USB console and data](08-usb-console-and-data.md).
