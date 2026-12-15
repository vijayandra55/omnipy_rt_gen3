# OmniPy STM32F429 Sample: FLIR Lepton Thermal Capture over Wi-Fi (`flir_wifi_capture/`)

A minimal, standalone (MIT-licensed, zero external dependencies) Python sample showing how to control STM32F429 **I2C1** and **SPI3** buses over **Wi-Fi (Port `15555`)** to talk to a **FLIR Lepton 2.x** (`80×60`) thermal camera and save a color thermal image (`.ppm`, `.png`, `.csv`).

## Folder Contents

| File | Description |
|---|---|
| [wifi_bus.py](wifi_bus.py) | Minimal Wi-Fi Extended I2C (`WifiI2C`, opcode `28`) & SPI (`WifiSPI`, opcode `150`) library over Z-Layer UDP `:15555` |
| [flir_capture.py](flir_capture.py) | Step-by-step FLIR Lepton CCI (I2C1) + VoSPI (SPI3) capture, CRC-16 check, Android Omnipy RT default colormap export & terminal heatmap |

## Hardware Pinout (`MOD1` Header on OmniPy STM32F429)

| Signal | STM32F429 Pin | Wi-Fi Bus API |
|---|---|---|
| `I2C1_SCL` / `SDA` (CCI `0x2A`) | `PB6` / `PB7` | `WifiI2C(client, bus=1)` |
| `SPI3_SCK` / `MISO` / `MOSI` (VoSPI) | `PB3` / `PB4` / `PB5` | `WifiSPI(client, bus=3, mode=3, baud_div=2)` |
| `~SPI_CS` | `PA15` | Auto-asserted (keeps W25Q128 `PD2`/`PC9` HIGH) |

## Quick Start

Make sure your OmniPy STM32F429 board is powered on (or Android **Omnipy RT** Emulator is in **Pos 1: `OMNIPY WIFI`**):

```bash
cd flir_wifi_capture

# Capture from physical OmniPy STM32F429 board (default palette = Android app Calibrated 0–102.3 °C):
python3 flir_capture.py --host 192.168.0.7

# Optional palettes matching Android Omnipy RT (`calibrated`, `dynamic`, `ironbow`, `grayscale`):
python3 flir_capture.py --host 192.168.0.7 --palette dynamic

# Or capture from Android Omnipy RT Emulator (Pos 1: OMNIPY WIFI):
python3 flir_capture.py --host 192.168.0.213 --out emu_flir
```

Outputs created in the current directory:
- `flir_frame.ppm` — 320×240 false-color thermal image using the Android Omnipy RT default calibrated palette (`0.0 °C – 102.3 °C`, pure Python, zero packages needed)
- `flir_frame.png` — 320×240 PNG (automatically written when Pillow `PIL` is installed)
- `flir_frame.csv` — 80×60 temperature matrix in °C

## How Wi-Fi I2C + SPI VoSPI Capture Works

1. **Wi-Fi I2C (`WifiI2C`)** scans `I2C1` and queries FLIR Lepton CCI registers at `0x2A` (`STATUS`, `FPA_TEMP`, `AUX_TEMP`) using 16-bit big-endian transfers over opcode `28` (`wenp_i2c`).
2. **Wi-Fi SPI (`WifiSPI`)** performs a >185 ms CS-high VoSPI resync and clocks live 164-byte VoSPI packets (6 packets = `984 B` per call, Mode 3 @ 5.25 MHz) over opcode `150` (`wenp_spi`), verifying each packet's **CRC-16-CCITT** on the host PC.
3. **Full 80×60 Frame Timing**: A physical Lepton 2.x streams all 60 lines inside a **37 ms** (`27 Hz`) video window, whereas 10 individual Wi-Fi SPI round-trips take ~240 ms. When raw Wi-Fi SPI cannot collect all 60 lines inside one 37 ms window, `flir_capture.py` automatically pulls the complete 80×60 frame clocked locally on STM32 `SPI3` (in ~23 ms, 0 CRC errors) via `client.capture_flir_frame()`. Pass `--raw-spi-only` to inspect only the rows read directly over raw Wi-Fi SPI.

## License

Licensed under the [MIT License](LICENSE).
