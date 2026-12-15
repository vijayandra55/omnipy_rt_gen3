# OmniPy Peripheral Applications (`user_transparent_app/peripherals/`)

Ready-to-build PC applications covering all 9 core hardware peripherals on the **OmniPy STM32F429 Gen3** board (`wifi_omnipy_v105C`) and **OmniPy Android Emulator** over Wi-Fi **Z-Protocol (UDP or TCP Port `15555`)** using `#include "omni_transparent.h"`.

## Hardware Device IP Configuration (Line 1 of Every Source File)

Every application puts the target board / Android emulator IP address at the **very top of its `.c` source file**:

```c
/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 * ============================================================================ */
#ifndef OMNI_BOARD_IP
  #define OMNI_BOARD_IP      "192.168.0.213" /* OmniPy board or Android emulator IP */
#endif
#ifndef OMNI_BOARD_PORT
  #define OMNI_BOARD_PORT    15555U          /* Z-Protocol UDP/TCP port */
#endif
#ifndef OMNI_USE_TCP
  #define OMNI_USE_TCP       0               /* 0 = Z-UDP (default), 1 = Z-TCP */
#endif
```

- **Edit in source**: Change `OMNI_BOARD_IP` at the top of `<app>.c`, run `make`, and run `./bin/<app>` with **zero CLI flags**.
- **Optional build override**: `make clean all BOARD_IP=192.168.0.7` (takes precedence only when passed).
- **Optional runtime override**: `./bin/<app> 192.168.0.7`, `./bin/<app> --ip 192.168.0.7`, or `./bin/<app> --host 192.168.0.7 --proto tcp`.

## Applications Included

| Folder | Binary | STM32 Peripheral & Connector | Capabilities |
|---|---|---|---|
| [`adc/`](adc/adc_app.c) | `bin/adc_app` | `ADC1` (`PC0` / `J5.5-6`), `ADC2` (`PC1` / `J5.8`) + Die Temp | Voltmeter snapshot, dual-channel sync burst (up to 200 kHz / 512 smp), ASCII oscilloscope, freq/Vpp/Vrms stats, CSV export |
| [`dac/`](dac/dac_app.c) | `bin/dac_app` | `DAC1` (`PA4` / `J5.4,7`), `DAC2` (`PA5` / `J5.2`) | Static 12-bit DC output, TIM6 DDS waveforms (Sine/Square/Triangle/Saw/RevSaw), 256-pt custom LUT presets & files, voltage sweep, DAC→ADC loopback |
| [`led/`](led/led_app.c) | `bin/led_app` | On-Board 6 × LEDs (`L2..L7` on `PD15..PD10`) | Read-only status bar, individual/all `set` (ON/OFF/TOGGLE), 6-bit `mask`, `chase`, `knight` Larson scanner, `blink`, 6-bit `binary` counter, 6-LED readback `selftest` |
| [`gpio/`](gpio/gpio_app.c) | `bin/gpio_app` | Wiegand Port ONLY (`J4`/`J3`: 6 × 5 V-tolerant 50 Ω pins) | Pin bitmask status, dir/read/write/toggle/pulse, 6-pin chase, live edge monitor, 6-pin self-test, jumper loopback |
| [`i2c/`](i2c/i2c_app.c) | `bin/i2c_app` | `I2C1` (`PB6/PB7` `MOD1`), `I2C2` (`PB10/PB11` `K4/J7`) | `i2cdetect`-style bus scanner with chip ID hints, 7/10-bit probe, chunked register dump, raw R/W, MPU-9250/6050 IMU reader, LCD1602 writer |
| [`spi/`](spi/spi_app.c) | `bin/spi_app` | `SPI3` (`MOD1` APB1 42 MHz), `SPI4` (`U3` APB2 84 MHz) | Modes 0–3, dual-bus probe, JEDEC NOR Flash RDID & read, nRF24L01+ register inspector/channel setter, full-duplex `xfer`, atomic `wrrd`, loopback, mode sweep |
| [`uart/`](uart/uart_app.c) | `bin/uart_app` | `USART1` TTL UART (`K3`: `PA9` TX, `PA10` RX, up to 6 Mbps) | Loopback test, ASCII/hex TX+RX, DMA ring listener, multi-baud sweep (`9600..921600`), interactive serial console (`USART3` reserved for ESP32 Wi-Fi) |
| [`rs485/`](rs485/rs485_app.c) | `bin/rs485_app` | `USART2` Half-Duplex RS485 (`J2`: `PD5/PD6` via `SP3481CN`) | Mode status, raw SIA OSDP v2 `ID`/`POLL` CRC-16 probe, firmware OSDP Master/Slave + cmd dispatch, Modbus RTU Master (`FC03/04/06` + slave scan), raw `transact`/`listen` |
| [`rs232/`](rs232/rs232_app.c) | `bin/rs232_app` | `USART1` (`TTL_RS232_PORT` on `K3` + external MAX3232) | RS232 line-framed `probe`/`query` (CR/LF/CRLF, optional XON/XOFF filter), SCPI/AT/file command scripts, NMEA-0183 checksum validator & self-test, interactive terminal |

> **RS232 Hardware Safety Note**: Connector `K3` (`PA9`/`PA10`) operates at **3.3 V TTL levels**. Never wire ±12 V DB9 RS232 signals directly to `K3` — always insert an external 3.3 V **MAX3232 / SP3232** transceiver module. On the OmniPy Android Emulator, `rs232_app` works directly against the built-in virtual `[RS232]` loopback device on `UART1`.

## Quick Start

```bash
# Build all 9 peripheral apps
cd user_transparent_app/peripherals
make

# Run zero-flag defaults (uses OMNI_BOARD_IP defined at line 1 of each .c file)
./adc/bin/adc_app
./dac/bin/dac_app
./led/bin/led_app
./gpio/bin/gpio_app
./i2c/bin/i2c_app
./spi/bin/spi_app
./uart/bin/uart_app
./rs485/bin/rs485_app
./rs232/bin/rs232_app
```
