# OmniPy RT Gen3 — Open-Source FLIR Lepton Live Thermal Camera GUI (`flir_thermal_gui`)

A cross-platform (Linux & Windows) open-source **Qt6 / Qt5** desktop application that pulls live `80×60` thermal images from a **FLIR Lepton** camera attached to **OmniPy RT Gen3** (`MOD1`) using the **`user_transparent_lib` STM32 I2C1 and SPI3 libraries**, and renders them live on screen with interactive temperature measurement.

---

## Architecture (Built on `user_transparent_lib`)

```text
+----------------------------------------------------------------------+
|  flir_thermal_gui (Qt6/Qt5 Open-Source Desktop Application)          |
|    MainWindow  <-- Live 80x60 ThermalCanvas (Hover, MAX/MIN/CTR,     |
|        ^           Colorbar, 4 Palettes, PNG/BMP/CSV Snapshot)       |
|        |                                                             |
|    ThermalWorker (QThread — non-blocking background capture loop)    |
|        |                                                             |
|    flir_spi_i2c_driver.c  (#include "omni_transparent.h")            |
|      ├── omni_i2c1_*  -> STM32 I2C1 (PB6/PB7 @ 400 kHz, addr 0x2A)   |
|      │                   Bus scan, CCI STATUS, FPA/AUX temp, FFC     |
|      └── omni_spi3_*  -> STM32 SPI3 (PB3/4/5, PA15 CS, Mode 3)       |
|                          164-byte VoSPI packets + CRC-16/XMODEM      |
+----------------------------------------------------------------------+
                     | Wi-Fi Z-Protocol (:15555) or USB-CDC
                     v
            OmniPy RT Gen3 Board (MOD1 -> FLIR Lepton)
             or Omnipy RT Android / PC Virtual Emulator
```

## Features

- **Direct `user_transparent_lib` I2C1 + SPI3 Driver (`flir_spi_i2c_driver.c`)**:
  - Configures STM32 **`I2C1`** (`400 kHz`), scans the bus, queries FLIR Lepton CCI (`0x2A`) `STATUS`, `FPA`, and `AUX` temperatures, and triggers hardware **Flat-Field Correction (FFC)** on demand.
  - Configures STM32 **`SPI3`** (`Mode 3`, selectable `1.31–10.5 MHz` clock), streams `164-byte` VoSPI packets in `6-packet (984 B)` reads within the `1024 B` Z-Protocol MTU, verifies **FLIR VoSPI CRC-16/XMODEM** on every row, and assembles live `80×60` frames.
  - Supports **Auto** (`SPI3 VoSPI` -> firmware frame fallback for the Omnipy RT emulator), **Strict Raw SPI3 VoSPI + I2C1**, and **Firmware Frame Pull + I2C1** modes.
- **Live Interactive On-Screen Thermal Viewer**:
  - Real-time upscaled `80×60` thermal canvas with vertical temperature colorbar.
  - 4 palettes matching Omnipy RT (`Calibrated 0–102.3 °C`, `Dynamic Auto-Range`, `Ironbow`, `Grayscale`).
  - Live **MAX (Hotspot)**, **MIN (Coldspot)**, and **Center** crosshairs plus **mouse-hover pixel `(x, y)` temperature in °C / °F**.
  - One-click **Save Snapshot** exporting `.png`, `.bmp`, and raw `.csv` temperature matrices.

---

## Build & Run

### Linux (Makefile / qmake6 or qmake)
```bash
# Install Qt6 + build tools once from repository root if needed:
# ./tools/install_tools.sh

cd user_transparent_app/flir_lepton/gui
make
./bin/flir_thermal_gui
```

### Linux or Windows (CMake — Cross-Platform)
```bash
cmake -S user_transparent_app/flir_lepton/gui -B build_flir_gui
cmake --build build_flir_gui
```

### Optional CLI Arguments
```bash
# Auto-connect over Wi-Fi Z-UDP to your OmniPy board or Android Omnipy RT Emulator
./bin/flir_thermal_gui --connect zudp://192.168.0.213:15555

# Force strict raw SPI3 VoSPI + I2C1 mode with Ironbow palette
./bin/flir_thermal_gui --connect zudp://192.168.0.213:15555 --spi-only --palette ironbow

# Auto-connect over USB-CDC
./bin/flir_thermal_gui --connect /dev/ttyACM0
```
