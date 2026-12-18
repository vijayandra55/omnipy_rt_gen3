# OmniPy UDP Broadcast Listener GUI (Device Discovery Combo List)

Self-contained open-source **Qt6 / Qt5** desktop application and reusable **C11 library** that listens for **UDP broadcast packets** (defaulting to OmniPy's broadcast beacon port **`15556`**, editable in UI) and dynamically builds a **deduplicated combo box list** of discovered senders:

- **Live Deduplicated Combo Box List** — every unique source IP that sends a UDP broadcast packet is added to the combo list and updated **in place** (device label, format tag, packet count, and last-seen timestamp) without disturbing your current selection
- **Auto-Glow Board Identify (LEDs `L2..L7` & Relay `K1`)** — selecting a discovered board in the combo box or table automatically lights up its on-board LEDs (`PD15..PD10`) and/or energizes mechanical Relay `K1` (`PD7 / J6`) over **Z-Protocol (`Z-UDP` / `Z-TCP :15555`)**, and automatically turns OFF the previously selected board when switching or exiting
- **Interactive Virtual LED & Relay Strip** — live glowing visual indicators for all 6 on-board LEDs (`L2..L7`) and SPDT Relay `K1`; click any LED or Relay in the GUI to toggle it directly on the selected board, or use **Glow / Identify** and **All OFF**
- **Multi-Format Auto-Decoder** — automatically decodes:
  - **OmniPy Z-Protocol (`0x55`)** frames (header validation, CRC-16 `0xABCD` verification, `msg_id`, opcode name, `icomm_prop` flags, and inner payload text/JSON)
  - **JSON** beacons (pretty-printed view + automatic extraction of `name`/`device`/`board`/`hostname`/`id`/`model`)
  - **Plain Text** beacons (with `KEY=VALUE` / `KEY: VALUE` label extraction)
  - **Raw Binary / Hex** datagrams (canonical 16-byte Hex + ASCII dump)
- **Synchronized Senders Table & Packet Inspector** — selecting a device in the combo box highlights its row in the table and displays its decoded payload, hex dump, timing, and byte statistics (and vice versa)
- **Clipboard & Export Helpers** — one-click **Copy IP**, **Copy Z-UDP URI (`zudp://<ip>:15555`)**, optional auto-expiry for inactive senders, format filtering, and CSV/JSON export
- **Built-In Test Broadcast Simulator** — send test OmniPy Z-Protocol, JSON, Plain Text, or Raw Hex broadcast packets to `255.255.255.255`, subnet broadcast, or `127.0.0.1` right from the GUI
- **Light Theme (default) + Dark Theme toggle**

> **100% Self-Contained:** Both this app and its bundled [`lib/`](lib/) directory compile completely standalone (with `make` or `cmake`) with zero external repository dependencies.

---

## Build & Run

### Full GUI (Makefile / qmake6 or qmake)
```bash
make
./bin/udp_broadcast_listener_gui
```

Optional CLI overrides:
```bash
./bin/udp_broadcast_listener_gui --port 15556 --bind 0.0.0.0
./bin/udp_broadcast_listener_gui --port 15556 --ctrl-port 15555 --dark
./bin/udp_broadcast_listener_gui --no-auto-glow
./bin/udp_broadcast_listener_gui --no-auto-start
```

### Full GUI (CMake — Linux & Windows)
```bash
cmake -S . -B build_cmake
cmake --build build_cmake -j
./build_cmake/udp_broadcast_listener_gui
```

### Standalone C11 Library Only (`lib/`)
```bash
make -C lib          # builds lib/libomni_udp_listener.a and lib/libomni_udp_listener.so
```

---

## Notes on Receiving UDP Broadcasts

- Keep **Bind IP** set to `0.0.0.0` (All Interfaces) on Linux so the kernel delivers limited broadcasts (`255.255.255.255`) as well as directed subnet broadcasts (e.g. `192.168.0.255`).
- Enable **`SO_REUSEPORT`** (checked by default) if multiple applications need to listen on UDP port `15556` simultaneously.

---

## License

MIT License — see [`LICENSE`](LICENSE).
