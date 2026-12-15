# MicroPython Sample: RS485 Half-Duplex (`rs485/`)

Half-duplex differential RS485 communication on connector **`J2`** (`USART2` DMA: `PD5` TX, `PD6` RX, automatic `PD4` DE / `PD3` ~RE transceiver direction control via `U5 SP3481CN`).

## Connector `J2` Pinout

| `J2` Pin | Signal | Notes |
|:---:|:---|:---|
| 1 | `+12V` | Auxiliary power output |
| 2 | `A` (`D+`) | Non-inverting differential line |
| 3 | `B` (`D-`) | Inverting differential line |
| 4 | `GND` | Signal ground reference |

## API Summary (`import rs485`)

| Function | Description |
|---|---|
| `rs485.init(baud=9600, nbits=8, stop=1, par=0)` | Initialize `USART2` half-duplex RS485 (switches out of OSDP if active) |
| `rs485.write(data)` | Transmit `bytes`/`str`/`list[int]` and wait for TX shift-register TC |
| `rs485.read(nbytes=64, timeout_ms=500)` | Receive up to `nbytes` within `timeout_ms`; returns exact `bytes` received |
| `rs485.available()` | Bytes currently buffered in DMA RX ring |
| `rs485.flush()` | Clear RS485 RX/TX ring buffers |
| `rs485.trx(data, rx_len=64, timeout_ms=500)` | Half-duplex helper: flush → transmit `data` → read reply |

## Bidirectional Hardware Test with PC USB-RS485 (`/dev/ttyUSB3`)

1. Start the PC host peer on `/dev/ttyUSB3`:
   ```bash
   python3 rs485_host_peer.py --port /dev/ttyUSB3 --baud 115200
   ```
2. In another terminal, download and run `rs485_demo.py` on the STM32:
   ```bash
   python3 ../run_mpy.py --host 192.168.0.2 rs485_demo.py
   ```
   The STM32 sends two ASCII pings and one binary `rs485.trx()` frame, and verifies all three replies returned by the host over `/dev/ttyUSB3`.
