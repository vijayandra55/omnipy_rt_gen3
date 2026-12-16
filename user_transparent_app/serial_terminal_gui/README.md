# OmniPy RT Gen3 — Open-Source HyperTerminal (`omni_serial_terminal`)

A cross-platform (**Linux & Windows**) open-source **Qt6 / Qt5 HyperTerminal GUI application** built for the **OmniPy STM32F429 board's physical RS485 (`USART2 / J2`) and TTL UART (`USART1 / K3`) ports** over `user_transparent_lib`, plus **Direct PC Serial / FTDI RS485** ports (`/dev/ttyUSB*`, `COM*`) with half-duplex RTS direction control.

---

## Classic HyperTerminal Features

- **Classic HyperTerminal Menu & Toolbar**:
  - `File` (New Connection, Open/Save `.omniht` Session Profiles, Port Properties `Ctrl+P` / `Alt+Enter`)
  - `Edit` (Copy, Paste to Host, Select All, Inline Find `Ctrl+F`, Clear Screen `Ctrl+L`)
  - `Call` (Connect `F5`, Disconnect `Shift+F5`, Reconnect, Send Break, Pause `F6`, Flush HW, USART1 Loopback Test)
  - `Transfer` (Send Text File with inter-line pacing delay, Send Binary File, **Live Capture Text / Raw Binary to File**, Save Scrollback)
  - `View` (**VT100 / ANSI**, ASCII, HEX, HEX+ASCII; **5 Color Themes** including Classic Dark, Phosphor Green CRT, Amber CRT, Classic White Paper, Midnight Blue; Font picker & `Ctrl++`/`Ctrl+-`/wheel zoom)
  - `Port` (Quick Port, Baud `1200..6300000`, Parity, Enter-Key EOL)
- **Interactive VT100 / ANSI Terminal Screen**:
  - Direct keyboard typing enabled by default — click the terminal and type immediately (Enter, Backspace erase, Ctrl+A..Z, VT100 arrow/home/end/pgup/pgdn, ANSI SGR colors, clear screen, right-click context menu, middle-click paste).
- **Authentic HyperTerminal Status Bar**:
  - Live connection elapsed timer (`● Connected  00:04:12`), clickable Port & Framing summary, flashing **TX / RX LED indicators**, formatted TX/RX byte counters, and `VT100` / `ECHO` / `CAP` badges.
- **Collapsible Macros & Custom Protocol Hook Dock (`F9`)**:
  - Kept neatly out of the way in a right-hand dock so the terminal screen dominates the window; toggle anytime for one-click macros (JSON import/export) and live RX protocol decoding (`custom_app_hooks.c`).
- **Dual Backend (STM32 OmniPy + Direct PC FTDI RS485)**:
  - **STM32F4 RS485 (`USART2 / J2`, `SP3481CN`)** — automatic `DE`/`~RE` switching by STM32 firmware.
  - **STM32F4 TTL UART (`USART1 / K3`, `PA9/PA10`)** — full-duplex up to 6.3 Mbps.
  - **Direct PC Serial / FTDI RS485** — cross-platform (`WIN32` & `LINUX`) host serial port with selectable RTS half-duplex TX control (`FTDI RS485 RTS=0 TX`, `RTS=1 TX`, or `None/Auto`).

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

### Live STM32 RS485 ↔ FTDI RS485 Side-by-Side HyperTerminal Example
```bash
# Window 1 — OmniPy STM32F4 Board RS485 (USART2 / J2) over Wi-Fi Z-UDP
./bin/omni_serial_terminal --connect zudp://192.168.0.8:15555 --port rs485 --baud 115200 --fmt 8N1

# Window 2 — Host PC FTDI FT4232H RS485 port (/dev/ttyUSB3 with RTS=0 TX half-duplex)
./bin/omni_serial_terminal --connect /dev/ttyUSB3 --port local --rts low --baud 115200 --fmt 8N1
```
