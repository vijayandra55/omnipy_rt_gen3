# OmniPy RT Gen3 (`omnipy_rt_gen3`) — Open-Source SDK, Applications & Virtual Board Suite

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![CI](https://github.com/vijayandra55/omnipy_rt_gen3/actions/workflows/ci.yml/badge.svg)](https://github.com/vijayandra55/omnipy_rt_gen3/actions/workflows/ci.yml)

Free and open-source host SDK, PC applications, OpenOCD/GDB bridge, standalone JTAG/SWD mass programmer GUI, and embedded learning suite for **OmniPy RT Gen3** (`STM32F429` + `ESP32`) hardware and the **Omnipy RT** virtual emulator.

---

## Repository Overview

```text
omnipy_rt_gen3/
├── user_transparent_lib/     # Zero-dependency C11/C++ host SDK (single #include "omni_transparent.h")
├── user_transparent_app/     # 18+ ready-to-build PC apps: OpenOCD/GDB bridge, Qt JTAG GUI, thermal & peripherals
├── virtual_board/            # Bare-metal STM32F429, FreeRTOS, MicroPython samples & Remote JTAG host tools
├── Makefile                  # Top-level convenience build & test runner
├── LICENSE                   # MIT License (+ FreeRTOS V10.3.1 MIT third-party notice)
└── .github/workflows/ci.yml  # Automated Linux build & loopback test suite
```

### What's Included

| Package | Description | Key Highlights |
|---|---|---|
| **[`user_transparent_lib/`](user_transparent_lib/README.md)** | Zero-dependency C11 (C++ compatible) host SDK over Wi-Fi **Z-Protocol (UDP/TCP `:15555`)** and **USB-CDC** | Single header `#include "omni_transparent.h"` covering `USART1` TTL UART, `USART2` RS-485/OSDP, `SPI3`/`SPI4`, `I2C1`/`I2C2`, `ADC1`/`ADC2`, `DAC1`/`DAC2` (discrete + TIM6 DDS), `Relay K1`, `GPIO`, `Wiegand`, `JTAG`/`SWD`/`SJTAG`, and `JLayer v1`; Makefile + CMake + loopback unit/integration suite |
| **[`user_transparent_app/`](user_transparent_app/README.md)** | Ready-to-build PC applications built on `user_transparent_lib` | **OpenOCD 0.12 / GDB bridge** (`jtag/omni_sjtag_openocd/`), **Qt5/Qt6 SPI-Flash Vault Mass Programmer GUI** (`jtag/omni_jtag_programmer_gui/`), **STM32F4 / nRF52 / RISC-V / Generic JTAG** programmers, **FLIR Lepton (80×60)** & **Melexis MLX90640 (32×24)** thermal apps, and **9 peripheral CLI tools** (ADC, DAC, LED, GPIO, I2C, SPI, UART, RS-485/OSDP, RS-232) |
| **[`virtual_board/`](virtual_board/README.md)** | End-user learning & virtual-board SDK (works with physical hardware or the **Omnipy RT** Android/PC emulator) | **MicroPython samples** (`led`, `relay`, `buzzer`, `ttl_uart`, `rs485`, `spi`, `i2c`, `adc`, `dac`, `dac_siggen`, `nrf24l01`, `jtag`) + `run_mpy.py` uploader, **Python Wi-Fi FLIR capture**, **C++17 Remote JTAG & LQFP-100 Boundary Scan CLIs** (`tools/`, `cli_jtag/`), **Bare-Metal** (`led_blink/`, `led_relay_buzzer/`), and **FreeRTOS V10.3.1** (`freertos_led_relay_buzzer/`) firmware projects |

---

## Quick Start (No Hardware Required to Build & Test)

### Prerequisites (Linux / Ubuntu / Debian)
```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake python3
# Optional, for the Qt5/Qt6 JTAG Mass Programmer GUI:
sudo apt-get install -y qt6-base-dev   # or qtbase5-dev
```

### Build & Run Tests from the Repository Root
```bash
# 1. Build user_transparent_lib (static .a + shared .so) and run the full loopback test suite
make test

# 2. Build all 17 C peripheral, thermal, and target JTAG programmer PC apps
make apps

# 3. Build the OpenOCD 0.12 / GDB wireless & USB-CDC SWD/JTAG bridge
make openocd-bridge

# 4. Build the C++17 Remote JTAG & Boundary Scan host utilities (virtual_board/tools & cli_jtag)
make tools

# 5. Optional: Build the Qt5/Qt6 JTAG/SWD Mass Programmer & SPI Flash Vault GUI
make jtag-gui
```

Or build the host SDK with **CMake** (Linux / macOS / Windows):
```bash
cmake -S user_transparent_lib -B build_lib
cmake --build build_lib
```

---

## Key Workflows

### 1. Host Peripheral Control (`user_transparent_lib`)
```c
#include "omni_transparent.h"
#include <stdio.h>

int main(void) {
    /* Connect over Wi-Fi Z-UDP, Z-TCP ("ztcp://..."), or USB-CDC ("serial:///dev/ttyACM0") */
    omni_device_t *dev = omni_connect("zudp://192.168.0.7:15555");
    if (!dev) return 1;

    char ver[128];
    if (omni_get_version(dev, ver, sizeof(ver)) == OMNI_OK)
        printf("Board: %s\n", ver);

    omni_usart1_open(dev, 115200, 8, 1, OMNI_UART_PARITY_NONE);
    omni_usart1_write_str(dev, "Hello from OmniPy RT Gen3!\r\n");

    omni_dac1_wave_sine(dev, 1000.0f, 2.0f, 1.65f);
    omni_disconnect(dev);
    return 0;
}
```
See [`user_transparent_lib/README.md`](user_transparent_lib/README.md) for the full STM32F429 pin map, Z-Protocol MTU/chunking table, and API reference.

### 2. Wireless / USB OpenOCD 0.12 & GDB Debugging (`omni_sjtag_openocd`)
```bash
cd user_transparent_app/jtag/omni_sjtag_openocd
make

# Terminal 1 — Start the OmniPy SWD/JTAG bridge (Wi-Fi or USB-CDC)
./omni_sjtag_bridge --target zudp://192.168.0.8:15555 --freq 1000000 --dma 1 \
    --openocd-swd-pty /tmp/omni_sjtag_swd

# Terminal 2 — Attach stock OpenOCD 0.12.0
openocd -f openocd_omni_swd.cfg

# Terminal 3 — Attach GDB
gdb-multiarch -ex "target remote 127.0.0.1:3333" -ex "monitor halt" -ex "info registers"
```
See [`user_transparent_app/jtag/omni_sjtag_openocd/README.md`](user_transparent_app/jtag/omni_sjtag_openocd/README.md) for direct GDB server mode, 4-wire JTAG (`remote_bitbang`), and direct flash commands.

### 3. Standalone Mass Programmer GUI (`omni_jtag_programmer_gui`)
Load `.hex`, `.elf`, `.srec`, or `.bin` firmware images into OmniPy's on-board **16 MB W25Q128 SPI Flash Vault** with tag names and IEEE CRC32 verification, auto-detect attached targets, and flash via PC or laptop-free using **`SW2`**:
```bash
cd user_transparent_app/jtag/omni_jtag_programmer_gui
make
./bin/omni_jtag_programmer_gui
```
See [`user_transparent_app/jtag/README.md`](user_transparent_app/jtag/README.md) and the board-to-board wiring guide:

![OmniPy Board-to-Board JTAG/SWD Wiring](user_transparent_app/jtag/omnipy_board_to_board_jtag_wiring.png)

### 4. Bare-Metal STM32F429, FreeRTOS & MicroPython (`virtual_board`)
Install the local open-source **Arm GNU Toolchain (`arm-none-eabi-gcc`)** without `sudo` and build the bare-metal or FreeRTOS V10.3.1 projects:
```bash
cd virtual_board
source setup_tools.sh

cd freertos_led_relay_buzzer
make
make jtag_program JTAG_HOST=<board-or-emulator-ip>
```
Or run MicroPython samples directly over Wi-Fi / USB-CDC:
```bash
cd virtual_board/micropython_samples
python3 run_mpy.py --host 192.168.0.7 led/led_demo.py
```
See [`virtual_board/README.md`](virtual_board/README.md) and [`virtual_board/micropython_samples/README.md`](virtual_board/micropython_samples/README.md).

---

## Hardware Compatibility

- **OmniPy RT Gen3** (`STM32F429` 180 MHz Cortex-M4 + `ESP32-WROOM-32E` Wi-Fi + `W25Q128` 16 MB SPI Flash + 10A SPDT Relay + RS-485/OSDP + 50 Ω-protected JTAG/SWD/GPIO port)
- **Omnipy RT Emulator** (Android & PC QEMU virtual board — supports `OMNIPY WIFI` on `:15555` and `REMOTE JTAG` on `:15554` / `:3333` / `:4545`)

---

## Contributing & License

Contributions, bug reports, and pull requests are welcome! See [CONTRIBUTING.md](CONTRIBUTING.md) to get started and [SECURITY.md](SECURITY.md) for responsible vulnerability reporting.

This repository is distributed under the **[MIT License](LICENSE)**.
