# Contributing

Thanks for your interest in TrailSense. / Grazie per l'interesse in TrailSense.

## Before you open a pull request

1. `pio test -e native` must pass (84 host tests).
2. `pio run -e trailsense` must build without new warnings in `src/`.
3. New pure-C++ logic (maths, formats, script engine) gets a host test in `test/`.
4. GPIO numbers live only in `src/board/BoardConfig.h`.
5. New settings are appended at the end of `storage::Settings` and bump
   `config::SETTINGS_VERSION` (see [Architecture](docs/en/09-architecture.md#extending-the-firmware)).
6. Update the documentation in **both** `docs/en` and `docs/it`.

## Principles

- If a value is not reliable, show that it is not reliable.
- No `delay()` in normal operation; tasks use `vTaskDelayUntil`.
- No module talks to the UI directly; data goes through `SystemState`.

## Reporting a bug

Open an issue with: board and module variant (N16R8, N8R2...), wiring changes,
the boot log from `pio device monitor`, and the output of `diag` from the USB console.
