# OmniPy STM32F429 End-User Learning SDK

Welcome to the **OmniPy STM32F429 End-User SDK** — a self-contained C / RTOS starter suite designed for learning bare-metal embedded programming and real-time operating systems (**FreeRTOS / MicroOS**) on the **STM32F429ZIT6** (ARM Cortex-M4) using either:

1. **Omnipy RT Android Phone Emulator** (no hardware required — flip the **BOARD SWITCH** to **Pos 2: REMOTE JTAG** and flash over Wi-Fi Port `15554`),
2. **Omnipy PC QEMU Emulator** (`./run_emu.sh` listening on `127.0.0.1:15554`), or
3. **Physical OmniPy STM32F429 Hardware** (via ST-LINK/V2.1 SWD).

---

## First-Time Setup (Zero-Root / Zero-Admin Local Install — Linux, macOS & Windows)

New to ARM GCC? Read **[README.tools](README.tools)** or simply run:

- **Linux / macOS:**
  ```bash
  source setup_tools.sh
  ```
- **Windows (Command Prompt / PowerShell):**
  ```bat
  setup_tools.bat
  ```

This single command downloads the official open-source **Arm GNU Toolchain (`arm-none-eabi-gcc`)** locally into `./toolchain/arm-gnu-toolchain/` (and builds the native C++ JTAG utilities on Linux/macOS) — without `sudo` or Administrator rights! On Windows, `freertos_led_relay_buzzer/` includes native `compile.bat`, `program.bat`, `run.bat`, and `run_debug.bat` scripts so you can compile and flash FreeRTOS straight to the **Omnipy RT Android Emulator** with zero WSL or `make` required.

---

## Included Distribution Contents

| Item | Level | Description | Key Concepts |
|---|---|---|---|
| [README.tools](README.tools) & [setup_tools.sh](setup_tools.sh) | Setup | Beginner-friendly guide + sourceable local installer for open-source ARM GCC and Remote JTAG tools | Zero-root install into `./toolchain/`, `./tools/bin/` & `./cli_jtag/bin/` |
| [tools/](tools/README.md) | Host JTAG Tool (MIT) | Self-contained open-source C++17 (`stm32_remote_jtag` + `libjlayer_client.a`) & Python 3 CLI for flashing & debugging apps in the Android / PC emulator | JLayer v1 (`:15554`), Flash/CRC32 Verify, Interactive Debugger, Debug6 UART |
| [cli_jtag/](cli_jtag/README.md) | Raw JTAG / BSR CLI (MIT) | Standalone open-source C++17 interactive menu & CLI for JTAG scan chain, 100-pin LQFP-100 Boundary Scan (`BSR`/`EXTEST`), CoreSight DAP & flashing | Raw JTAG/DAP (`:4545`), TAP IDCODE, 100-Pin Boundary Scan, Flash & CPU control |
| [micropython_samples/](micropython_samples/README.md) | MicroPython Samples (MIT) | Per-peripheral MicroPython scripts (`led/`, `relay/`, `buzzer/`, `ttl_uart/`, `rs485/`, `spi/`, `i2c/`, `adc/`, `dac/`, `dac_siggen/`, `nrf24l01/`) + zero-dependency Wi-Fi/USB uploader (`run_mpy.py`) | `import led/relay/buzzer/uart/rs485/spi/i2c/adc/temp/dac/siggen`, Z-Layer `:15555` & USB-CDC upload |
| [flir_wifi_capture/](flir_wifi_capture/README.md) | Wi-Fi SPI/I2C Host Sample (MIT) | Minimal zero-dependency Python Wi-Fi-extended I2C (`WifiI2C`) & SPI (`WifiSPI`) library + FLIR Lepton `80×60` thermal image capture (`.ppm`/`.png`/`.csv`) | `wenp_i2c` (`:15555`), `wenp_spi` (`SPI3` Mode 3 VoSPI + CRC-16), Android default thermal colormap |
| [led_blink/](led_blink/README.md) | Beginner (Bare-Metal) | Minimal bare-metal STM32F429 starter template controlling LED1–LED6, Relay, Buzzer, `SW2`, and Debug6 UART | Cortex-M4 vector table, RCC/GPIO/USART6 MMIO registers, 1 ms SysTick |
| [led_relay_buzzer/](led_relay_buzzer/README.md) | Beginner–Intermediate (Bare-Metal) | Full non-blocking bare-metal twin of the FreeRTOS demo with `compile.sh`, `program.sh`, `run.sh`, `run_debug.sh` | Non-blocking `millis()` timers, Relay pulse, speed cycling, SRAM watch struct |
| [freertos_led_relay_buzzer/](freertos_led_relay_buzzer/README.md) | Intermediate (RTOS / MicroOS) | Self-contained **FreeRTOS V10.3.1** multitasking firmware (kernel bundled inside the project directory) | Preemptive tasks, `vTaskDelayUntil()`, Queues, Mutex, Software Timers, `heap_4`, stack watermarks |

Each utility (`tools/`, `cli_jtag/`) and project folder is **100% standalone** and released under the [MIT License](LICENSE) — so any folder can be zipped and supplied directly to students or end users as open source.

---

## How the Two-Position Board Switch Works (Omnipy RT Emulator)

In the **Omnipy RT** Android app (**Emu Mode → Board** tab), a two-position **BOARD SWITCH** lets learners switch safely between the full OmniPy Wi-Fi platform and bare-metal / FreeRTOS JTAG programming:

| Switch Position | Active Mode | Active Network Ports | What You Can Do |
|---|---|---|---|
| **Pos 1 (Default)** | **OMNIPY WIFI** | `TCP/UDP :15555` (Z-Layer), `UDP :15556` (Beacon) | Run OmniPy main firmware & MicroPython; control board via Wi-Fi Z-Layer protocol. **Remote JTAG ports (`:15554`, `:3333`, `:4545`) are strictly closed.** |
| **Pos 2 (Non-OmniPy)** | **REMOTE JTAG** | `TCP :15554` (JLayer v1), `TCP :3333` (GDB RSP), `TCP :4545` (Raw JTAG) | Compile, flash (`make jtag_program`), single-step (`make debug`), and stream Debug6 UART (`make uart`) for your own STM32F429 C / FreeRTOS firmware. |

Flipping the switch back to **Pos 1 (`OMNIPY WIFI`)** immediately stops user firmware/JTAG servers and restores OmniPy Z-Layer Wi-Fi mode.

---

## OmniPy STM32F429 Board Pin Map

| Peripheral | STM32F429 Pin | Polarity | Notes |
|---|---|---|---|
| **LED1 – LED6** (`L2`–`L7`) | `PD15` – `PD10` | Active HIGH | Red, Blue, Orange, White, Green, Yellow |
| **Relay K1** | `PD7` | Active HIGH | `1` = Closed / Energized, `0` = Open |
| **Buzzer** | `PA6` | Active HIGH | `1` = Buzzing, `0` = Off |
| **User Switch SW2** | `PA8` | Active LOW | Internal pull-up enabled (`0` = Pressed) |
| **Debug6 UART** | `USART6` (`0x40011400`) | 115200 8N1 | Live console streamed over JTAG Port `15554` |

---

## Quick Start (Any Project)

1. **Install prerequisites**:
   - ARM GCC toolchain (`arm-none-eabi-gcc`) — auto-detected from `$PATH` or Xilinx Vitis (`override with make TOOLCHAIN=/path/to/arm-none-eabi`)
   - Python 3 (standard library only — zero external `pip` packages needed for `tools/stm32_remote_jtag.py`)
2. **Switch emulator to Remote JTAG mode** (Android app: **Pos 2: REMOTE JTAG**; PC: `./run_emu.sh`).
3. **Build, flash, and run**:
   ```bash
   cd freertos_led_relay_buzzer   # or cd led_blink
   make                           # compile bin/user_app.elf, .bin, .hex, .lss, .sym
   make jtag_program JTAG_HOST=<emulator-ip>   # flash via :15554, verify CRC32 & run
   make uart JTAG_HOST=<emulator-ip>           # watch live Debug6 UART output
   make debug JTAG_HOST=<emulator-ip>          # interactive JTAG debugger
   make restore JTAG_HOST=<emulator-ip>        # restore factory OmniPy firmware
   ```
   *(You can also set `IP=<emulator-ip>` once in `emulator.ini` so you don't need to pass `JTAG_HOST=` each time.)*

---

## Standard SDK File Structure (`makefile` / `config.inc` / `config.src`)

All OmniPy User SDK projects follow the same modular build convention:
- **`config.inc`** — Toolchain auto-detection (`TOOLCHAIN`), optimization level (`OPT_LEVEL`), include paths (`INCL_DIR`), and Cortex-M4 compiler/linker flags (`MCU_FLAGS`, `CFLAGS`, `LDFLAGS`).
- **`config.src`** — Source file registry (`SRC += ...`, `ASM_SRC += ...`) and linker script (`LINKERFILE`). Add new C modules here.
- **`makefile`** — Standard build, disassembly/symbol generation, and Remote JTAG programming/debugging targets (`all`, `jtag_program`, `run`, `flash`, `debug`, `uart`, `restore`, `clean`).
- **`emulator.ini`** — Target IP address and JLayer TCP port (`15554`).
