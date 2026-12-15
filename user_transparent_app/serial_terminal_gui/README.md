# OmniPy RT Gen3 — Open-Source STM32F4 Serial & RS485 HyperTerminal (`omni_serial_terminal`)

A cross-platform (Linux & Windows) open-source **Qt6 / Qt5 HyperTerminal-style desktop application** that communicates over the **OmniPy STM32F429 board's physical TTL UART (`USART1`) and Half-Duplex RS485 (`USART2`)** ports using `user_transparent_lib` (`#include "omni_transparent.h"`).

Designed both as a ready-to-use end-user terminal **and** as a clean starter template for users writing their own custom UART / RS485 desktop applications.

---

## Hardware Ports Driven on the OmniPy STM32F429 Board

| STM32F4 Peripheral | Board Connector & Pins | Transparent Lib API | Capabilities |
|---|---|---|---|
| **USART1 (TTL UART)** | **K3**: `PA9` (TX), `PA10` (RX), GND | `omni_usart1_*` | Full-duplex TTL UART up to **6.3 Mbps**, 8 KB DMA RX ring, built-in loopback test |
| **USART2 (RS485)** | **J2**: `+12V`, `A/F+`, `B/F-`, GND (`PD5`/`PD6`, `SP3481CN`) | `omni_rs485_usart2_*` | Half-duplex RS485 with automatic `DE` (`PD4`) / `~RE` (`PD3`) switching by STM32F4 firmware |

> Note: `USART3` (`PD8`/`PD9`) is connected to the on-board ESP32 Wi-Fi bridge carrying Z-Protocol traffic and stays reserved.

---

## Architecture (Built for End-User Customization)

```text
+-------------------------------------------------------------------------+
|  omni_serial_terminal (Qt6/Qt5 Open-Source HyperTerminal + Starter App) |
|    MainWindow (Menus, Startup Port Setup Dialog, TX Bar, Macro Bank)    |
|      ├── TerminalView  (ASCII / HEX / HEX+ASCII, Live Keystrokes, Log)  |
|      ├── custom_app_hooks.c  <-- EDIT HERE FOR YOUR CUSTOM PROTOCOL!    |
|      │     • Custom one-click macro buttons                             |
|      │     • Live RX frame parser / decoder panel                       |
|      └── SerialWorker (QThread — non-blocking RX poll & TX queue)       |
|            └── serial_port_driver.c  (#include "omni_transparent.h")    |
|                  ├── omni_usart1_*       -> STM32F4 USART1 TTL UART(K3) |
|                  └── omni_rs485_usart2_* -> STM32F4 USART2 RS485 (J2)   |
+-------------------------------------------------------------------------+
                       | Wi-Fi Z-Protocol (:15555) or USB-CDC
                       v
              OmniPy RT Gen3 STM32F429 Board
```

---

## Key Features

- **Configure Baud Rate, Data Bits, Parity & Stop Bits Anywhere**:
  - **Startup Port Setup Dialog**: Appears automatically on startup (configurable via `Port -> Show Port Setup Dialog on Startup`) and remembers your last settings via `QSettings`.
  - **Menu Bar (`Port (STM32F4)`)**: Full `Serial / RS485 Port Settings... (Ctrl+P)` dialog plus quick sub-menus for Port (`USART1` / `USART2`), Baud Rate (`1200 .. 6300000`), and Parity (`None` / `Even` / `Odd`).
  - **Live Top Bar**: Change STM32F4 port, baud rate, bits (`8`/`9`), parity (`N`/`E`/`O`), and stop bits (`1`/`2`) and click **Apply** without disconnecting.
  - **Startup CLI Flags**: `--connect`, `--port`, `--baud`, `--fmt` (`8N1`, `8E1`, ...), `--bits`, `--parity`, `--stop`.
- **Full HyperTerminal Experience**:
  - **Live Keystrokes mode** (click terminal pane and type directly, including Enter, Backspace, Ctrl+C/D, arrow keys, clipboard paste).
  - **Command TX bar** with **Up/Down history**, **ASCII or HEX**, **Line Endings** (`None`/`CR`/`LF`/`CR+LF`), **Auto-CRC** (`Modbus CRC-16`, `OSDP CRC-16`, `XOR8`), **RS485 Half-Duplex Request-Reply (`Transact`)**, and **Auto-Repeat** periodic polling.
  - **ASCII**, **HEX**, and **16-byte HEX + ASCII** display views, timestamps, local echo, TX/RX byte counters, **Send File**, **Save Log (.txt / raw .bin)**, **Flush HW**, and **STM32F4 USART1 Loopback Test**.
- **Built-In User Customization Points**:
  - **Runtime Macro Bank**: Add, edit, delete, save, and load custom command button banks as JSON without recompiling.
  - **Code Extension Hook (`custom_app_hooks.c`)**: Edit `decode_user_custom()` and `omni_custom_default_presets()` to turn this terminal into your own custom Modbus/sensor/PLC/modem application.

---

## Build & Run

### Linux (Makefile / qmake6 or qmake)
```bash
cd user_transparent_app/serial_terminal_gui
make
./bin/omni_serial_terminal
```

### Linux or Windows (CMake — Cross-Platform)
```bash
cmake -S user_transparent_app/serial_terminal_gui -B build_serial_terminal
cmake --build build_serial_terminal
```

### Startup CLI Examples
```bash
# Open with startup STM32F4 Port Setup dialog (default)
./bin/omni_serial_terminal

# Auto-connect to STM32F4 TTL UART1 (K3) at 115200 8N1 over Wi-Fi Z-UDP
./bin/omni_serial_terminal --connect zudp://192.168.0.7:15555 --port uart1 --baud 115200 --fmt 8N1

# Auto-connect to STM32F4 RS485 (J2) at 19200 8E1 (Modbus RTU)
./bin/omni_serial_terminal --connect zudp://192.168.0.7:15555 --port rs485 --baud 19200 --parity even --stop 1

# Auto-connect over USB-CDC
./bin/omni_serial_terminal --connect /dev/ttyACM0 --port uart1 --baud 921600
```
