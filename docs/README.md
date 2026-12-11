# OpenT90B Documentation Index

Central map of all architecture, reverse-engineering, safety, and design documents in this repository.

## 1. Visual Design & UI

| Document | Description |
|---|---|
| [`design/DESIGN.md`](design/DESIGN.md) | Canonical visual system contract: 160×40 RGB565 layout, 12×12 icon grids, palette, and sync rules with `firmware/src/board.c`. |
| [`design/ui-themes.html`](design/ui-themes.html) | Interactive 1:1 browser simulator for the GC9D01 display (4× zoom, RGB565-quantized). |
| [`reconstruction/ui-and-menu.md`](reconstruction/ui-and-menu.md) | Reverse-engineered stock UI state machine (`ui_dispatch`), 16-item menu, font bitmaps, and `0x70`-byte settings layout. |

## 2. Thermal Control, Safety & Diagnostics

| Document | Description |
|---|---|
| [`reconstruction/thermal-gates.md`](reconstruction/thermal-gates.md) | Thermal safety gates, PWM fail-safe stop on main-loop stall, polarity findings, and preset progression. |
| [`reconstruction/pid-tuning.md`](reconstruction/pid-tuning.md) | Heater PID v4 architecture, ADC spike rejection, rise-rate forecast, hold calibration, and 400 °C verification results. |
| [`reconstruction/buzzer-test.md`](reconstruction/buzzer-test.md) | Heater-off diagnostic build (`buzzer-test`) for buzzer melodies, accelerometer deadband, and auto-rotation. |
| [`reconstruction/release.md`](reconstruction/release.md) | Hardware bring-up log, bootloader `.boot_meta` (`0x08005800`) unlock, pinout verification, and cold/hot bring-up milestones. |

## 3. Reverse Engineering & Reference Traces

| Document | Description |
|---|---|
| [`reconstruction/baseline.md`](reconstruction/baseline.md) | Stock binary SHA-256 baseline and procedure to regenerate Ghidra/SVD register maps. |
| [`reconstruction/reference-traces.md`](reconstruction/reference-traces.md) | Unicorn emulation traces for reset, clocks, DMA, ADC, SPI1, display transfers, timers, and IWDG. |
| [`reconstruction/unresolved.md`](reconstruction/unresolved.md) | Open reverse-engineering items (indirect jump tables, code/data boundaries, SVD bases). |
| [`reconstruction/traces/`](reconstruction/traces/) | Raw `.tsv`, `.bin`, and `.txt` trace artifacts referenced by `reference-traces.md` and `ui-and-menu.md`. |
