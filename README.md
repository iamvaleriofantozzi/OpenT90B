# 🔥 OpenT90B

![OpenT90B Hero Banner](docs/design/hero-banner.gif)

**Freeing the ALIENTEK T90B USB-C Soldering Iron — one register at a time.** ⚡🛠️

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![MCU](https://img.shields.io/badge/MCU-NSING%20N32L403%20(Cortex--M4)-orange.svg)](docs/reconstruction/baseline.md)
[![Firmware](https://img.shields.io/badge/Firmware-Clean--Room%20C11-brightgreen.svg)](firmware/src/)
[![Releases](https://img.shields.io/github/v/release/iamvaleriofantozzi/OpenT90B?label=Release)](https://github.com/iamvaleriofantozzi/OpenT90B/releases)

OpenT90B is a **clean-room, open-source C11 firmware** and hardware reverse-engineering project for the **ALIENTEK T90B** smart soldering iron.  
No stock bootloader mods, no closed-source blobs — just full control over your own hardware. ✨

---

## 💡 Why OpenT90B?

Make your soldering iron truly **yours**:

- 🔓 **Liberate your T90B** — Break free from closed-source vendor firmware while keeping the stock USB HID bootloader intact (restore stock anytime in one command).
- 🎨 **100% Customizable UI/UX** — Own every single pixel of the 40×160 RGB565 display: layout, palette, 12×12 icons, and themes, with a live 1:1 browser simulator ([`docs/design/ui-themes.html`](docs/design/ui-themes.html)).
- 🌡️ **Custom Temperature Profiles & Presets** — Define your own preset ladder (`50, 100, 200, 300, 350, 400 °C` or whatever fits your workflow) in [`firmware/include/config.h`](firmware/include/config.h), driven by a tuned PID v4 controller.
- 🔊 **Custom Sounds & Audio Cues** — Hack the buzzer melodies and toggle boot, target-reached, key, and sleep cues independently.
- 🧭 **Custom Gestures & Accelerometer** — Tune auto-rotation, motion deadband, and sleep/wake sensitivity directly in C.
- 💻 **Native macOS / Linux / Windows Flashing** — Ditch Windows-only vendor tools: flash over USB HID from any OS with [`flash_atk.py`](firmware/tools/flash_atk.py).
- 🧪 **Test Before You Flash** — Verify UI, safety gates, and PID logic in 1 second on your PC with host unit tests (`make -C firmware test`) and the **Unicorn** CPU emulator.

---

## ⚠️ Safety First & Disclaimer

> **🚨 NO WARRANTY — USE AT YOUR OWN RISK:**  
> This project is experimental, unofficial, and not affiliated with ALIENTEK. **The author assumes NO responsibility or liability** for hardware damage, bricked devices, burns, fire hazards, property damage, or personal injury resulting from building, flashing, modifying, or using this firmware or any documentation in this repository. You use this project **entirely at your own risk**.

- 🛡️ **Safe by default:** standard builds ship with heating **disabled** (`T90B_HEATER_ENABLED=0`). Heating is only enabled on explicit targets like `heater-presets`.
- 💾 **Keep a stock backup:** grab the official `t90.atk` from ALIENTEK's website so you can always restore stock firmware in seconds.
- 👀 **Never leave a hot iron unattended:** read [`docs/reconstruction/thermal-gates.md`](docs/reconstruction/thermal-gates.md) before flashing any heating build.

---

## ✨ What's Inside

| Area | Highlights | Deep Dive |
|---|---|---|
| 🔍 **Reverse Engineering** | 415 functions mapped with Ghidra + Unicorn traces; unlocked `.boot_meta` (`0x08005800`) and `.atk` USB HID protocol (`VID 0x19F5 / PID 0x3245`). | [`docs/reconstruction/reference-traces.md`](docs/reconstruction/reference-traces.md) |
| 🧱 **Clean-Room C11 Firmware** | Bare-metal `-Wall -Wextra -Werror -nostdlib` firmware for NSING N32L403 (`0x08005000` load base) with `IWDG` watchdog and hardware fault latching. | [`firmware/src/`](firmware/src/) |
| 🌡️ **Tuned PID v4** | ADC spike rejection, rise-rate forecast, device-calibrated hold bias, and band-limited integral — hits **400 °C** with **~0.1 °C overshoot**. | [`docs/reconstruction/pid-tuning.md`](docs/reconstruction/pid-tuning.md) |
| ⚙️ **Custom Presets** | Edit temperature presets (`50, 100, 200, 300, 350, 400 °C`) and safety ceiling in one clean header. | [`firmware/include/config.h`](firmware/include/config.h) |
| 🎨 **RGB565 UI & Audio** | 40×160 `GC9D01` framebuffer, 12×12 icon contract, interactive 1:1 HTML theme lab, 5 audio switches, sleep/wake, and auto-rotate. | [`docs/design/DESIGN.md`](docs/design/DESIGN.md) |
| 📊 **Flash Fault Journal** | Circular flash logger capturing transient faults, thermal spikes, and manual snapshots (hold **B** while heating, then stop) with CSV export. | [`firmware/tools/read_heat_log.py`](firmware/tools/read_heat_log.py) |

> 📚 Looking for the full hardware map, pinout, or bring-up logs? Start at **[`docs/README.md`](docs/README.md)**.

---

## 🚀 Quick Start

### 🧰 Prerequisites
- **Flashing a prebuilt release:** Python 3 + [`uv`](https://docs.astral.sh/uv/) (for `hidapi`).
- **Building from source:** `arm-none-eabi-gcc` (see [`firmware/toolchain.lock`](firmware/toolchain.lock)) + host C compiler (`cc`) for unit tests.

### ⚡ Option A — Flash a Prebuilt Release (Fastest)
1. Download a `.atk` image from **[GitHub Releases](https://github.com/iamvaleriofantozzi/OpenT90B/releases)**:
   - `opent90b-vX.Y.Z-safe.atk` → **heater OFF** (great for safe UI/hardware testing)
   - `opent90b-vX.Y.Z-heater-presets.atk` → **full PID + presets** (`T90B_HEATER_ENABLED=1`)
2. Put your T90B into USB HID bootloader mode and check connection:
   ```sh
   uv run --with hidapi python3 firmware/tools/flash_atk.py --info
   ```
3. Flash the firmware:
   ```sh
   uv run --with hidapi python3 firmware/tools/flash_atk.py /path/to/opent90b-vX.Y.Z-safe.atk
   ```

### 🛠️ Option B — Build, Test & Flash from Source
```sh
# 1. Run host unit tests (UI, safety state machine, PID presets, heat log)
make -C firmware test

# 2. Build safe default firmware (T90B_HEATER_ENABLED=0)
make -C firmware clean all

#    Or build the tuned PID preset firmware (edit firmware/include/config.h first if you want custom presets!)
make -C firmware heater-presets

#    Or build the heater-off buzzer & auto-rotate diagnostic
make -C firmware buzzer-test

# 3. Optional: verify safe boot & TIM1 state in Unicorn emulator
uv run --with unicorn==2.1.4 python3 firmware/sim/verify_differential.py

# 4. Flash custom build (defaults to firmware/build/t90b.atk)
./scripts/flash-custom.sh
```

### 🔄 Restore Stock Firmware
Drop your official ALIENTEK `t90.atk` into the repo root and run:
```sh
./scripts/flash-original.sh
```

---

## 🔬 Hardware Pinout at a Glance

- **Display (`GC9D01`, 40×160 RGB565 on `SPI1`):** `PB3` SCK · `PB5` MOSI · `PA10` CS · `PD0` DC · `PA6` BL
- **Buttons (active-low):** `PA15` (A) · `PB4` (B)
- **Sensing (`ADC1` injected):** `Vin`, Tip temperature, NTC cold-junction
- **Outputs:** Heater PWM `PA0` · Buzzer `PA7` (`TIM1_CH1N`)

---

## 📊 Diagnostics & Releases

### Export Persistent Heat Logs
Mount the device's read-only `FLASH.BIN` dump (export before reflashing) and convert it to CSV:
```sh
python3 firmware/tools/read_heat_log.py /path/to/FLASH.BIN > heat-log.csv
```
*(On macOS, omit the path if a single `/Volumes/*/FLASH.BIN` is mounted.)*

### 🏷️ Versioning & Automated Releases
Versions live in [`VERSION`](VERSION). Pushing an annotated `v*` tag triggers [`.github/workflows/release.yml`](.github/workflows/release.yml) to run tests, compile both `.atk`/`.bin` release variants, generate `SHA256SUMS.txt`, and publish a GitHub Release automatically:
```sh
git tag -a v0.1.0 -m "OpenT90B v0.1.0"
git push origin v0.1.0
```

---

## 📁 Repository Map

```text
├── firmware/            # Clean-room C11 firmware, tests, Unicorn/Renode sim & Python tools
│   ├── include/         # config.h (user presets!), t90b.h, heat_log.h
│   ├── src/             # startup.c, board.c, heater.c, ui.c, heat_log.c, main.c
│   └── tools/           # pack_atk.py, flash_atk.py, read_heat_log.py
├── scripts/             # Quick flash wrappers (flash-custom.sh, flash-original.sh)
├── docs/                # Full documentation hub (docs/README.md), DESIGN.md & traces/
├── analysis/            # Ghidra Java scripts, Unicorn tracers & function index
├── VERSION              # Current firmware version
└── LICENSE              # MIT License
```

---

## 🗺️ Roadmap

- [x] Reverse-engineer stock firmware, memory map, and `.atk` USB HID bootloader
- [x] Clean-room C11 firmware with safe heater-off hardware bring-up
- [x] Hardware-verified LCD, buttons, `Vin`, tip detection, fault latching, buzzer, sleep & auto-rotate
- [x] Tuned closed-loop PID v4 up to 400 °C + customizable `config.h` presets
- [ ] Persist user settings (audio, sleep, presets) in flash across resets
- [ ] Ship the redesigned UI/UX from [`docs/design/DESIGN.md`](docs/design/DESIGN.md) 🎨

---

## 📜 License & Legal Note

- All clean-room firmware, scripts, and documentation in this repo are licensed under the **MIT License** ([`LICENSE`](LICENSE)).
- Original vendor binaries (`t90.atk`, `analysis/t90-app.bin`), disassembly/pseudocode dumps, device backups, and local Ghidra databases are excluded via [`.gitignore`](.gitignore) and are **not** distributed here.
