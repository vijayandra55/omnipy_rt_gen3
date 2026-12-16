# STM32 JTAG / SWD End-User Programmer (`jtag_programmer/stm32`)

Open-source (**MIT License**), **100% self-contained** end-user programmer suite for flashing, verifying, erasing, reading, and resetting connected **STM32** microcontrollers via an **OmniPy Gen3** board or **JLayer v1** remote JTAG server, available in both **CLI** and **Qt6/Qt5 GUI** forms with real-time **progress status** and **detailed timestamped logging**.

## Self-Contained Folder Layout

Each subfolder is completely standalone (with its own bundled `lib/` C11 SDK, `LICENSE`, `Makefile`, and `CMakeLists.txt`) and can be copied, distributed, or built independently anywhere on Linux or Windows with zero parent-repo dependencies:

- [`cli/`](cli/README.md) — Standalone command-line programmer (`bin/stm32_programmer_cli`) + bundled `lib/`
- [`gui/`](gui/README.md) — Standalone Qt6 / Qt5 desktop GUI programmer (`bin/stm32_programmer_gui`) + bundled `lib/`

## Build Everything

```bash
make          # Builds both cli and gui
make cli      # Builds CLI only
make gui      # Builds Qt GUI only
make clean    # Cleans build artifacts
```

## Wiring (`OmniPy Wiegand Port J4 / J3` -> External STM32 Board)

| OmniPy Pin | STM32F429 Pin | 2/3-Wire ARM SWD | 4/5-Wire JTAG |
|---|---|---|---|
| `J4.2` (`GND`) | `VSS` | Target `GND` | Target `GND` |
| `J4.3` (`WD0`) | `PE10` | Target `SWCLK` (`PA14`) | Target `TCK` (`PA14`) |
| `J4.4` (`WD1`) | `PE9` | Target `SWDIO` (`PA13`) | Target `TMS` (`PA13`) |
| `J3.1` (`RED`) | `PE8` | *(unused)* | Target `TDI` (`PA15`) |
| `J3.2` (`GRN`) | `PE7` | *(unused)* | Target `TDO` (`PB3`) |
| `J3.3` (`YEL`) | `PA3` | Target `NRST` *(optional)* | Target `NRST` *(optional)* |
