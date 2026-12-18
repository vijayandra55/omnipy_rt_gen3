# OmniPy User Transparent Applications (`user_transparent_app`)

Ready-to-build PC applications demonstrating how users connect external sensors or target boards to an **OmniPy STM32F429 Gen3** board and run native PC software over Wi-Fi **Z-Protocol (UDP or TCP Port `15555`)** using the single master header `#include "omni_transparent.h"` from [`../user_transparent_lib`](../user_transparent_lib/README.md).

## Clean Modular Build Layout (`config.opt` / `config.inc` / `config.src` / `Makefile`)

Every application folder is self-contained and follows the exact same 4-file build layout so a new user can understand and extend it at a glance:

- **Line 1 of every `<app>.c`** — Defines `OMNI_BOARD_IP` (plus `OMNI_BOARD_PORT` and `OMNI_USE_TCP`) right at the very top of the source file. Edit it once, run `make`, and run the binary with **zero CLI flags** — or override at runtime with `./bin/<app> <ip>`, `--ip <ip>`, or `--host <ip>`.
- **`config.opt`** — Optional build-time overrides (`make clean all BOARD_IP=192.168.0.7`); left empty by default so edits to `OMNI_BOARD_IP` in source take effect directly.
- **`config.inc`** — Include paths (`INCL_DIR`) and linked libraries (`CONFIG_LIB`).
- **`config.src`** — Source files (`SRC += ...` for C, `CPP_SRC += ...` for C++).
- **`Makefile`** — Compiles objects and links the executable into `bin/<app_name>`.

## Applications Included

| Folder | Output Binary | Description |
|---|---|---|
| [`board_demo_gui/`](board_demo_gui/README.md) | `bin/board_demo_gui` | **Self-Contained Open-Source Qt6/Qt5 Board Dance & I/O Showcase GUI** (interactive 6-LED array `L2..L7`, animated Relay `K1`, Buzzer `PA6`, 6 choreographed dances, live C11 SDK code preview, Light/Dark themes) |
| [`udp_broadcast_listener_gui/`](udp_broadcast_listener_gui/README.md) | `bin/udp_broadcast_listener_gui` | **Self-Contained Open-Source Qt6/Qt5 UDP Broadcast Listener & Discovery Combo List GUI** (default UDP `:15556` OmniPy beacon port, deduplicated live sender combo box, Z-Protocol/JSON/Text/Hex auto-decoder, built-in test broadcast sender, Light/Dark themes) |
| [`signal_generator_gui/`](signal_generator_gui/README.md) | `bin/signal_generator_gui` | **Self-Contained Open-Source Qt6/Qt5 Dual-Channel Signal Generator & Live ADC Oscilloscope GUI** (50 kHz TIM6 DDS DAC0/DAC1, 256-pt custom LUT editor, 200 kHz ADC scope, FFT spectrum, X-Y Lissajous & loopback self-test, Light/Dark themes) |
| [`jtag_programmer/stm32/`](jtag_programmer/stm32/README.md) | `cli/bin/stm32_programmer_cli`, `gui/bin/stm32_programmer_gui` | **Self-Contained Open-Source STM32 JTAG/SWD Programmer (CLI & Qt6/Qt5 GUI)** (USB-CDC / Wi-Fi / JLayer, live progress & log, `.hex/.bin/.elf/.srec`, Light/Dark themes) |
| [`flir_lepton/gui/`](flir_lepton/gui/README.md) | `bin/flir_thermal_gui` | **Self-Contained Open-Source Live Qt6/Qt5 FLIR Thermal Camera GUI** (`I2C1` CCI + `SPI3` Mode 3 VoSPI live screen display, hover °C/°F, FFC, PNG/BMP/CSV snapshot, Light/Dark themes) |
| [`serial_terminal_gui/`](serial_terminal_gui/README.md) | `bin/omni_serial_terminal` | **Self-Contained Open-Source Qt6/Qt5 STM32F4 HyperTerminal** (`USART1` TTL UART `K3` + `USART2` RS485 `J2`, menu/startup baud & parity setup, live keystrokes, HEX/ASCII, CRC, JSON macros, Light/Dark themes) |
| [`jtag/omni_jtag_programmer_gui/`](jtag/omni_jtag_programmer_gui/Makefile) | `bin/omni_jtag_programmer_gui` | **Self-Contained Open-Source Qt6/Qt5 JTAG/SWD Vault Mass Programmer GUI** (Light/Dark themes) |
| [`flir_lepton/simple_sample/`](flir_lepton/simple_sample/Makefile) | `bin/flir_simple_sample` | Minimal FLIR Lepton starter (line-1 `OMNI_BOARD_IP` + optional `[IP]` / `--ip` override) |
| [`flir_lepton/`](flir_lepton/Makefile) | `bin/flir_lepton_app` | Full FLIR Lepton 80×60 app (`I2C1` CCI + `SPI3` VoSPI CRC-16 + ANSI + PPM/BMP/CSV) |
| [`mlx90640/simple_sample/`](mlx90640/simple_sample/Makefile) | `bin/mlx90640_simple_sample` | Minimal Melexis MLX90640 starter (line-1 `OMNI_BOARD_IP` + optional `[IP]` / `--ip` override) |
| [`mlx90640/`](mlx90640/Makefile) | `bin/mlx90640_app` | Full Melexis MLX90640 32×24 app (`I2C1`/`I2C2`, EEPROM calibration, ANSI + PPM/BMP/CSV) |
| [`jtag/stm32f4_arm/`](jtag/stm32f4_arm/Makefile) | `bin/stm32f4_programmer` | External ARM STM32F4 programmer (Wiegand SWD `J4/J3` or JLayer v1 `TCP:15554`) |
| [`jtag/nrf52_arm/`](jtag/nrf52_arm/Makefile) | `bin/nrf52_programmer` | External ARM Nordic nRF52 SWD programmer (FICR + NVMC flash) |
| [`jtag/riscv_jtag/`](jtag/riscv_jtag/Makefile) | `bin/riscv_programmer` | External RISC-V Debug Spec 0.13 JTAG programmer (`DTMCS`/`DMI`/`SBA`) |
| [`jtag/generic_jtag_scan/`](jtag/generic_jtag_scan/Makefile) | `bin/jtag_chain_scanner` | Universal IEEE 1149.1 JTAG multi-TAP chain scanner & IR/DR shift tool |
| [`peripherals/adc/`](peripherals/adc/Makefile) | `bin/adc_app` | `ADC1`/`ADC2` voltmeter, dual-channel burst ASCII oscilloscope, die temp & CSV export |
| [`peripherals/dac/`](peripherals/dac/Makefile) | `bin/dac_app` | `DAC1`/`DAC2` precision DC source, TIM6 DDS waveforms, 256-pt custom LUT & loopback |
| [`peripherals/gpio/`](peripherals/gpio/Makefile) | `bin/gpio_app` | Wiegand-port (`J4`/`J3`) 6-pin GPIO controller, chase sequencer, edge monitor & self-test |
| [`peripherals/i2c/`](peripherals/i2c/Makefile) | `bin/i2c_app` | `I2C1`/`I2C2` bus scanner, register dump/R/W, MPU-9250 IMU reader & LCD1602 writer |
| [`peripherals/spi/`](peripherals/spi/Makefile) | `bin/spi_app` | `SPI3`/`SPI4` multi-mode tool, JEDEC NOR Flash ID/read, nRF24L01+ inspector & loopback |
| [`peripherals/uart/`](peripherals/uart/Makefile) | `bin/uart_app` | `USART1` (`K3`) TTL UART loopback, ASCII/hex TX/RX, baud sweep & interactive console |
| [`peripherals/rs485/`](peripherals/rs485/Makefile) | `bin/rs485_app` | `USART2` (`J2`) RS485 raw transact, Modbus RTU Master (`FC03/04/06`) & OSDP Master/Slave |
| [`peripherals/rs232/`](peripherals/rs232/Makefile) | `bin/rs232_app` | `USART1` (`TTL_RS232_PORT` + MAX3232) RS232 SCPI/AT script, NMEA-0183 validator & terminal |

## Quick Start

```bash
# Build & run the minimal FLIR starter (set your board IP in config.opt or on make cmdline)
cd user_transparent_app/flir_lepton/simple_sample
make clean all BOARD_IP=192.168.0.7
./bin/flir_simple_sample

# Build & run the minimal MLX90640 starter on STM32 I2C1 (or I2C_BUS=2)
cd ../../mlx90640/simple_sample
make clean all BOARD_IP=192.168.0.7 I2C_BUS=1
./bin/mlx90640_simple_sample

# Build all 8 peripheral apps (edit OMNI_BOARD_IP at line 1 of each .c file)
cd user_transparent_app/peripherals
make

# Or build all 16 application targets from the top level
cd ..
make
```

## Optional Runtime CLI Overrides

All full applications also support optional runtime flags:

```bash
./flir_lepton/bin/flir_lepton_app --host 192.168.0.7 --proto tcp --palette ironbow --out flir_out
./mlx90640/bin/mlx90640_app --host 192.168.0.7 --bus 2 --rate 4 --out mlx_out
./jtag/stm32f4_arm/bin/stm32f4_programmer --mode swd --host 192.168.0.7 flash firmware.bin
./jtag/nrf52_arm/bin/nrf52_programmer --host 192.168.0.7 probe
./jtag/riscv_jtag/bin/riscv_programmer --host 192.168.0.7 halt
./jtag/generic_jtag_scan/bin/jtag_chain_scanner --host 192.168.0.7
./peripherals/adc/bin/adc_app --cmd burst --ch 1 --rate 20000 --samples 256
./peripherals/dac/bin/dac_app --cmd wave --ch 1 --shape sine --freq 500 --amp 2.2
./peripherals/gpio/bin/gpio_app --cmd selftest
./peripherals/i2c/bin/i2c_app --cmd scan --bus both
./peripherals/spi/bin/spi_app --cmd probe
./peripherals/uart/bin/uart_app --cmd loopback
./peripherals/rs485/bin/rs485_app --cmd osdp-probe
./peripherals/rs232/bin/rs232_app --cmd script --profile scpi
```
