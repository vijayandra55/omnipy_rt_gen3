# MicroPython Sample: nRF24L01 / nRF24L01+ Radio over SPI (`nrf24l01/`)

Complete standalone MicroPython driver and register inspector for an **nRF24L01 / nRF24L01+** 2.4 GHz RF transceiver module plugged into socket **`U3`** (logical `SPI1` → STM32 `SPI4`).

## Hardware Wiring (`U3` 2×4 Header)

| `U3` Pin | Signal | STM32F429 Pin | Notes |
|:---:|:---|:---|:---|
| 1 | `GND` | `GND` | Ground |
| 2 | `VCC` | `+3.3 V` | 3.3 V power supply |
| 3 | `CE` | `PA7` | Chip Enable (RX/TX active) |
| 4 | `CSN` | `PE11` | SPI Chip Select (auto-framed by `spi` module) |
| 5 | `SCK` | `PE12` | `SPI4_SCK` (Mode 0, 1 MHz) |
| 6 | `MOSI` | `PE14` | `SPI4_MOSI` |
| 7 | `MISO` | `PE13` | `SPI4_MISO` |
| 8 | `IRQ` | `PC4` | Active-low interrupt output |

## What `nrf24l01_demo.py` Does

1. Initializes `SPI1` (`bus=1`, `1 MHz`, Mode 0) via `import spi`.
2. Probes the module and non-destructively identifies **`nRF24L01+` (Plus)** vs classic **`nRF24L01`** via `RF_SETUP` bit 5 (`RF_DR_LOW`).
3. Reads and decodes **all 25 registers** (`0x00 CONFIG` through `0x1D FEATURE`), including:
   - Channel & RF frequency (`2400 + RF_CH` MHz), air data rate (`250 kbps` / `1 Mbps` / `2 Mbps`), and output power (`-18` to `0 dBm`)
   - 5-byte addresses `RX_ADDR_P0`, `RX_ADDR_P1`, and `TX_ADDR`
   - Pipe payload widths `RX_PW_P0..P5`, `FIFO_STATUS`, `DYNPD`, and `FEATURE`
4. Runs a **non-destructive write → verify → restore self-test** on 1-byte (`RF_CH`, `SETUP_RETR`, `RX_PW_P0`) and 5-byte (`TX_ADDR`) registers, restoring every register to its exact original contents.

## Download & Run

```bash
python3 ../run_mpy.py --host 192.168.0.2 nrf24l01_demo.py
```
