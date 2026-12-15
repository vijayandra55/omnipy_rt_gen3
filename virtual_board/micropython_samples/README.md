# OmniPy STM32F429 MicroPython Peripheral Sample Suite (`micropython_samples/`)

Open-source ([MIT License](LICENSE)) standalone MicroPython scripts for every core peripheral on the **OmniPy STM32F429** (`wifi_omnipy_v105C`) board — organized into separate per-peripheral directories, complete with a zero-dependency host uploader/runner ([run_mpy.py](run_mpy.py)) that downloads and runs scripts on the STM32 over **Wi-Fi (`TCP`/`UDP :15555`)** or **USB-CDC (`/dev/ttyACM1`)**.

---

## Included Peripheral Directories

| Directory | MicroPython Module | Hardware Peripheral & Connector | What the Sample Demonstrates |
|---|---|---|---|
| [led/](led/README.md) | `import led` | `LED0`–`LED5` (`PD15`–`PD10`, `L2`–`L7`) | `on`, `off`, `toggle`, `write`, `read` verification + bounce chase |
| [relay/](relay/README.md) | `import relay` | Relay `K1` (`PD7`, Connector `J6`) | `on`, `off`, `toggle`, `write`, `read` state verification & pulses |
| [buzzer/](buzzer/README.md) | `import buzzer` | Piezo Buzzer `BZ1` (`PA6`) | `on`, `off`, `toggle`, `write`, `read`, timed `beep(ms)` |
| [ttl_uart/](ttl_uart/README.md) | `import uart` | TTL `USART1` DMA (`PA9`/`PA10`, Connector `K3`) | `init(1, baud, ...)`, `flush`, `write`, `available`, `read` + loopback check |
| [rs485/](rs485/README.md) | `import rs485` | Half-Duplex RS485 `USART2` DMA (`PD5`/`PD6` + `PD4` DE / `PD3` ~RE, `J2`) | `init`, `flush`, `write`, `read`, `trx` + bidirectional PC peer ([rs485_host_peer.py](rs485/rs485_host_peer.py) for `/dev/ttyUSB3`) |
| [spi/](spi/README.md) | `import spi` | `SPI1` (`U3` → HW `SPI4` `PE11`–`14`) & `SPI2` (`MOD1` → HW `SPI3` `PA15`/`PB3`–`5`) | `init`, `xfer`, `write`, `read`, `write_read` + auto nRF24L01+ register test |
| [i2c/](i2c/README.md) | `import i2c` | `I2C1` (`PB6`/`PB7`, `MOD1`) & `I2C2` (`PB10`/`PB11`, `K4`) | Multi-bus `init`, `port`, `scan`, `read`, `write` + auto sensor probe |
| [adc/](adc/README.md) | `import adc`, `import temp` | `ADC0` (`PC0`, `J5` pins 5 & 6), `ADC1` (`PC1`, `J5` pin 8), on-die temp sensor | `read_raw`, `read_mv`, `read_voltage`, `read_temp`, 200 kHz DWT-timed `capture` |
| [dac/](dac/README.md) | `import dac` | `DAC0` (`PA4`, `J5` pins 4 & 7) & `DAC1` (`PA5`, `J5` pin 2) | `start`, `stop`, `write`, `write_voltage`, `read` (`DAC->DOR`) + optional `J5` loopback |
| [dac_siggen/](dac_siggen/README.md) | `import siggen`, `dac.siggen_*` | Dual-channel **50 kHz** `TIM6` hardware DDS on `DAC0`/`PA4` & `DAC1`/`PA5` | Sine, PWM Square, Triangle, Sawtooth, RevSaw, Custom 64-pt LUT, dual-ch & timed auto-stop |
| [nrf24l01/](nrf24l01/README.md) | `import spi` | **nRF24L01 / nRF24L01+** RF transceiver on socket `U3` (`SPI1` / HW `SPI4`) | Chip detection, key register readout (`CONFIG`, `RF_CH`, `TX_ADDR`, `RX_ADDR_P0`), non-destructive `RF_CH` R/W test |

---

## Quick Start: Download & Run Any Script

Make sure your OmniPy STM32F429 board is powered on (or Android **Omnipy RT** Emulator is in **Pos 1: `OMNIPY WIFI`**). On Gen3 firmware (`v1.2.x`+), `run_mpy.py` automatically reboots the board after staging a script into SPI Flash so the bootloader installs it into Internal Flash Sector 23 before execution.

```bash
cd micropython_samples

# 1. Run via Wi-Fi Z-UDP (default, Port 15555):
python3 run_mpy.py --host 192.168.0.2 led/led_demo.py
python3 run_mpy.py --host 192.168.0.2 relay/relay_demo.py
python3 run_mpy.py --host 192.168.0.2 buzzer/buzzer_demo.py
python3 run_mpy.py --host 192.168.0.2 ttl_uart/ttl_uart_demo.py
python3 run_mpy.py --host 192.168.0.2 spi/spi_demo.py
python3 run_mpy.py --host 192.168.0.2 i2c/i2c_demo.py
python3 run_mpy.py --host 192.168.0.2 adc/adc_demo.py
python3 run_mpy.py --host 192.168.0.2 dac/dac_demo.py
python3 run_mpy.py --host 192.168.0.2 dac_siggen/dac_siggen_demo.py
python3 run_mpy.py --host 192.168.0.2 nrf24l01/nrf24l01_demo.py

# 2. Run RS485 bidirectional hardware test with /dev/ttyUSB3:
python3 rs485/rs485_host_peer.py --port /dev/ttyUSB3 --baud 115200 &
python3 run_mpy.py --host 192.168.0.2 rs485/rs485_demo.py

# 3. Or run over USB-CDC instead of Wi-Fi:
python3 run_mpy.py --usb /dev/ttyACM1 led/led_demo.py

# 4. Optionally tail STM32 Debug6 console logs while executing:
python3 run_mpy.py --host 192.168.0.2 --console /dev/ttyUSB2 led/led_demo.py
```

---

## License

Licensed under the [MIT License](LICENSE).
