# MicroPython Sample: SPI Master (`spi/`)

Hardware SPI master transactions on **SPI1** (`U3` nRF2401/SPI socket → STM32 `SPI4`) and **SPI2** (`MOD1`/`J10`/`J11` → STM32 `SPI3`).

## Hardware Pinout

| Logical Bus | Connector | STM32 Peripheral | Pins | Notes |
|:---:|:---|:---|:---|:---|
| `bus=1` | `U3` (nRF24/SPI) | `SPI4` | `PE11` ~CS, `PE12` SCK, `PE13` MISO, `PE14` MOSI | Auto software CS framing |
| `bus=2` | `MOD1`/`J10`/`J11` | `SPI3` | `PA15` ~CS, `PB3` SCK, `PB4` MISO, `PB5` MOSI | Keeps on-board W25Q128 CS (`PD2`/`PC9`) HIGH |

## API Summary (`import spi`)

| Function | Description |
|---|---|
| `spi.init(bus=1, clock_hz=1000000, mode=0)` | Configure SPI bus (`1` or `2`), clock frequency (Hz), and SPI mode (`0..3`) |
| `spi.xfer([bus,] data)` | Full-duplex CS-framed transfer; returns `bytes` of same length |
| `spi.write([bus,] data)` | CS-framed transmit; returns bytes written |
| `spi.read([bus,] nbytes)` | CS-framed receive; returns `bytes` |
| `spi.write_read([bus,] tx_data, rx_len)` | Single-CS transmit followed immediately by receive; returns `bytes` |

## Download & Run

```bash
python3 ../run_mpy.py --host 192.168.0.2 spi_demo.py
```

If an **nRF24L01+** module is plugged into `U3`, `spi_demo.py` automatically detects it, dumps `STATUS`/`CONFIG`/`RF_CH`/`TX_ADDR`/`RX_ADDR_P0`, and runs a non-destructive `RF_CH` write → read-back → restore check.
