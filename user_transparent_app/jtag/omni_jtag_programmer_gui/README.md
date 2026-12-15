# OmniPy JTAG / SWD Mass Programmer & W25Q128 SPI Flash Vault GUI

A native C++17 Qt5 / Qt6 desktop programmer application that turns your **OmniPy Gen3 (STM32F429)** board into a standalone & PC-assisted **JTAG / SWD Mass Programmer**.

## Features

1. **USB-CDC & Wi-Fi / Emulator Connectivity**:
   - Auto-scans `/dev/ttyACM*` & `/dev/ttyUSB*` and highlights OmniPy USB-CDC boards (`VID:PID 2429:0041`).
   - Also supports Wi-Fi / QEMU / Android Emulator connections over `zudp://127.0.0.1:15555` and `ztcp://127.0.0.1:15555`.
2. **16 MB W25Q128 SPI3 Flash Image Vault (`0x90240000..0x90EFFFFF`, 12.75 MB usable)**:
   - Loads large **Intel HEX (`.hex`)**, **ELF32 (`.elf`)**, **Motorola S-Record (`.srec`/`.s19`)**, and **Raw Binary (`.bin`)** firmware files.
   - Automatically parses non-contiguous address ranges into up to **8 independently selectable segments**.
   - Uploads firmware with user-chosen **tag name**, **vendor**, **interface**, **default clock frequency**, live KB/s progress bar, and full IEEE CRC32 verification.
   - Supports setting any saved slot as the **Standalone `SW2` Default** (flash targets offline with zero PC attached by holding `SW2` for 0.6s!).
3. **External Target Probe & Mass Programming (Wiegand Port `J4`/`J3`)**:
   - Manual & live **Auto-Detect** target probing with clear **ATTACHED (green)** / **NOT ATTACHED (red)** banner (`DPIDR/IDCODE`, `AP_IDR`, `CPUID`, `DevID`, Flash/RAM KB, TAP count).
   - Select **Interface** (`SWD` / `JTAG`), **Vendor** (`Auto-Detect`, `STM32F4xx`, `STM32F1xx`, `Nordic nRF52`, `Generic Cortex-M`, `RISC-V Debug 0.13`, `Generic JTAG`), and **Clock Frequency** (`10 kHz` – `4 MHz` or custom Hz).
   - Program **all or selected segments** of a saved Vault tag **OR** directly program a **Raw W25Q128 SPI Flash Address Pointer**.
   - **Mass Production Mode**: live `PASS`/`FAIL` counters, cycle time ms, and **Auto-Program on New Target Attach** for hands-free production jigs.

## Build & Run

```bash
make
./bin/omni_jtag_programmer_gui
```

Optional CLI flags:
```bash
# Auto-connect to QEMU or USB-CDC and preload an Intel HEX file
./bin/omni_jtag_programmer_gui --connect zudp://127.0.0.1:15555 --load path/to/firmware.hex
./bin/omni_jtag_programmer_gui --connect serial:///dev/ttyACM0
```
