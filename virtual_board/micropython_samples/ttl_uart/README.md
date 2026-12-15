# MicroPython Sample: TTL UART1 (`ttl_uart/`)

Full-duplex 3.3V TTL serial communication on connector **`K3`** (`USART1` DMA: `PA9` TX, `PA10` RX).

## Connector `K3` Pinout

| `K3` Pin | Signal | STM32F429 Pin | Notes |
|:---:|:---|:---|:---|
| 2 | `RX` | `PA10` | 3.3V TTL RX (DMA2 Stream 5) |
| 3 | `TX` | `PA9` | 3.3V TTL TX (DMA2 Stream 7) |
| 4 | `+12V` | — | **Do NOT connect to TX/RX!** |
| 6 | `GND` | `GND` | Signal ground |

> **Hardware Loopback Tip**: Place a jumper between `K3` Pin 2 (`RX`) and Pin 3 (`TX`) to verify 100% TX → RX round-trip data integrity.

## API Summary (`import uart`)

| Function | Description |
|---|---|
| `uart.init(uart=1, baud=115200, nbits=8, stop=1, par=0)` | Configure baud rate, data bits (`8`/`9`), stop bits (`1`/`2`), parity (`0=N, 1=E, 2=O`) |
| `uart.write(uart_id, data)` | Transmit `bytes`, `str`, or `list[int]`; returns bytes sent |
| `uart.read(uart_id, nbytes=64, timeout_ms=200)` | Read up to `nbytes` waiting up to `timeout_ms`; returns exact `bytes` received |
| `uart.available(uart_id=1)` | Return byte count waiting in DMA RX ring buffer |
| `uart.flush(uart_id=1)` | Clear RX/TX ring buffers |

## Download & Run

```bash
python3 ../run_mpy.py --host 192.168.0.2 ttl_uart_demo.py
```
