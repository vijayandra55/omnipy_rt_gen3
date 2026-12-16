# OmniPy Board Dance & I/O Showcase GUI (LEDs, Relay K1 & Buzzer)

Self-contained open-source Qt6 / Qt5 desktop showcase that demonstrates how easy it is to drive the **OmniPy STM32F429 Gen3** hardware over Wi-Fi (`Z-UDP` / `Z-TCP`) or USB-CDC using the bundled C11 SDK:

- **6 On-Board LEDs (`L2..L7` on `PD15..PD10`)** — clickable virtual LED array synced live with the board
- **Mechanical Relay `K1` (`PD7` / `J6`)** — live animated SPDT schematic (`COM ↔ NC/NO`) with click counter & pulse mode
- **On-Board Buzzer (`PA6`)** — chirp buttons, continuous hold, and rhythmic chimes (`Startup`, `Doorbell`, `Victory Fanfare`, `Triple Alert`)
- **6 Choreographed Board Dance Modes** — `Grand Symphony Dance`, `Knight Rider`, `6-Bit Binary Counter`, `Center Bloom Wave`, `Party Strobe & Relay Groove`, and `SOS Morse Beacon`, with live tempo slider and independent Relay/Buzzer toggles
- **Live C11 SDK Call Preview** — displays the exact open-source C11 API calls executing in real time alongside a copyable starter snippet
- **Light Theme (default) + Dark Theme toggle**

> **100% Self-Contained:** Both this app and its bundled [`lib/`](lib/) directory compile completely standalone (with `make` or `cmake`) with zero external repository dependencies.

---

## Build & Run

### Full GUI (Makefile / qmake6 or qmake)
```bash
make
./bin/board_demo_gui --connect zudp://192.168.0.8:15555 --dance grand
```

### Full GUI (CMake — Linux & Windows)
```bash
cmake -S . -B build_cmake
cmake --build build_cmake -j
./build_cmake/board_demo_gui
```

### Standalone C11 Library Only (`lib/`)
```bash
make -C lib          # builds lib/libomni_board_demo.a and lib/libomni_board_demo.so
```

---

## License

MIT License — see [`LICENSE`](LICENSE).
