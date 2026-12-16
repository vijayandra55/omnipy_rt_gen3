# OmniPy STM32 JTAG / SWD Programmer — Self-Contained Open-Source CLI

A **100% self-contained**, cross-platform (Linux & Windows) open-source C11 command-line programmer for flashing, verifying, erasing, reading, and resetting connected **STM32** microcontrollers via an **OmniPy Gen3** board (USB-CDC or Wi-Fi Z-UDP/Z-TCP) or a **JLayer v1** remote JTAG server, with live progress bars and timestamped logging.

All required transport, GPIO, SWD, JTAG, SPI Vault, JLayer, and STM32 flash-engine sources are bundled directly inside [`lib/`](lib/) under the MIT License — copy this `cli/` folder anywhere and build with zero external dependencies.

## Build (Standalone — Linux or Windows)

```bash
make
# Produces: ./bin/stm32_programmer_cli
```

Or with CMake:
```bash
cmake -B build && cmake --build build
# Produces: ./build/stm32_programmer_cli (plus reusable static library libstm32_prog_lib.a)
```

## Quick Usage Examples

```bash
# 1. Discover connected OmniPy USB-CDC serial ports
./bin/stm32_programmer_cli scan-ports

# 2. Detect and inspect the connected STM32 chip over USB-CDC
./bin/stm32_programmer_cli -c serial:///dev/ttyACM0 probe

# 3. Program an Intel HEX / ELF / SREC / BIN firmware with live progress & log file
./bin/stm32_programmer_cli -c serial:///dev/ttyACM0 program app.hex --log-file flash.log

# 4. Program over Wi-Fi Z-UDP using direct TIM8+DMA2 SJTAG streaming at 2 MHz
./bin/stm32_programmer_cli -c zudp://192.168.0.7:15555 -b sjtag --freq 2M program firmware.bin --addr 0x08000000

# 5. Program against an OmniPy Virtual Board / JLayer v1 server
./bin/stm32_programmer_cli -c jlayer://127.0.0.1:15554 program firmware.hex

# 6. Verify existing STM32 flash contents against a file
./bin/stm32_programmer_cli -c serial:///dev/ttyACM0 verify app.hex

# 7. Read 256 bytes from STM32 flash as hex dump (or save to dump.bin)
./bin/stm32_programmer_cli -c serial:///dev/ttyACM0 read - --addr 0x08000000 --size 256
./bin/stm32_programmer_cli -c serial:///dev/ttyACM0 read dump.bin --addr 0x08000000 --size 65536

# 8. Erase and Reset
./bin/stm32_programmer_cli -c serial:///dev/ttyACM0 erase --addr 0x08000000 --size 65536
./bin/stm32_programmer_cli -c serial:///dev/ttyACM0 reset
```

## Backends (`-b / --backend`)

| Mode | Description |
|---|---|
| `auto` *(default)* | Automatically picks `jlayer` for `jlayer://` / `:15554`, otherwise probes OmniPy for `fw` -> `sjtag` -> `swd-gpio` |
| `fw` | In-Firmware Programmer + W25Q128 SPI3 Vault (`CMD 174`/`173`) — supports all 20 STM32 families (`F0..WBA`), `SWD`/`JTAG`/`AUTO`, and optional `--k8` |
| `sjtag` | Direct PC-to-STM32 streaming via TIM8+DMA2 (`CMD 175`) — zero SPI Vault staging, supports `STM32F0/F1/F2/F3/F4/F7/G0/G4/L4` |
| `swd-gpio` | Zero-firmware-change Wiegand GPIO bit-bang SWD fallback (`J4.3=SWCLK`, `J4.4=SWDIO`, `J3.3=nSRST`) |
| `jlayer` | High-speed JLayer v1 Remote JTAG TCP (`:15554`) |
