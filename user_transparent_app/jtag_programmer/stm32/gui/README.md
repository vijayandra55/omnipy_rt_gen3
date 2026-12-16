# OmniPy STM32 JTAG / SWD Programmer — Self-Contained Open-Source Qt GUI

A **100% self-contained**, cross-platform (Linux & Windows) open-source C++17 **Qt6 / Qt5** desktop programmer application built for end users to detect, erase, program, verify, read/dump, and reset connected **STM32** microcontrollers with real-time **progress status** and a **color-coded, filterable activity log**.

All required transport, GPIO, SWD, JTAG, SPI Vault, JLayer, and STM32 flash-engine sources are bundled directly inside [`lib/`](lib/) under the MIT License — copy this `gui/` folder anywhere and build with only Qt6/Qt5 Widgets installed.

## Features

- **Flexible Connectivity**: USB-CDC Serial (auto-detects OmniPy `2429:0041` on Linux & `COM*` on Windows), Wi-Fi Z-UDP / Z-TCP (`:15555`), and JLayer v1 Remote JTAG (`:15554`).
- **Multi-Backend Engine**: Auto-selection or explicit choice between In-Firmware + W25Q128 SPI Vault (all 20 STM32 families), Direct TIM8+DMA2 SJTAG/SWD Streaming, Zero-FW-Change Wiegand GPIO SWD, and JLayer v1.
- **Multi-Format Firmware Loader**: Intel HEX (`.hex`), ELF32 (`.elf`), Motorola S-Record (`.srec`), and Raw Binary (`.bin`) with **drag-and-drop** loading and segment table inspection.
- **Live Progress Status Panel**: Visual 6-stage pipeline indicator (`Probe -> Stage -> Erase -> Program -> Verify -> Reset`), live percentage progress bar, transferred bytes, throughput (`KB/s`), elapsed time, and `PASS`/`FAIL`/`ABORTED` result badge.
- **Light & Dark Themes**: Clean Light Theme (default for end users) and Dark Theme switchable anytime via the top-bar button or `View -> Light Theme / Dark Theme` menu (persisted across sessions).
- **Live Activity Log & Hex Dump**: Timestamped, color-coded log with severity filter (`Debug+`, `Info+`, `Warnings & Errors`), auto-scroll toggle, `Copy Log`, and `Save Log...`, plus a Memory Hex Dump tab and built-in STM32 Wiring Guide.

## Build & Run (Standalone — Linux or Windows)

```bash
make
./bin/stm32_programmer_gui
```

Or with CMake:
```bash
cmake -B build && cmake --build build
./build/stm32_programmer_gui
```

Optional CLI launch arguments:
```bash
./bin/stm32_programmer_gui --connect serial:///dev/ttyACM0 --load path/to/firmware.hex
./bin/stm32_programmer_gui --connect zudp://192.168.0.8:15555 --freq "1 MHz" --load full.hex --program --exit-on-done --log-file flash.log
./bin/stm32_programmer_gui --connect jlayer://127.0.0.1:15554 --backend jlayer --load path/to/firmware.bin
```
