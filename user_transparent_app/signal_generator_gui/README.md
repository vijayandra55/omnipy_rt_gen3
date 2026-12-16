# OmniPy Dual-Channel Signal Generator & Live ADC Oscilloscope GUI

Self-contained open-source Qt6 / Qt5 desktop application for generating dual independent analog waveforms on the **OmniPy STM32F429 Gen3** 12-bit DACs (`TIM6` 50 kHz hardware DDS) and visualizing/measuring live feedback on both 12-bit ADCs (up to 200 kHz burst capture).

> **Zero external repository dependencies** — the required C11 Z-Protocol transport, DAC, and ADC drivers are bundled under [`lib/`](lib/), so this folder can be copied and built standalone anywhere on Linux or Windows.

---

## Hardware Loopback Wiring (2×4 Connector `J5`)

On the OmniPy STM32F429 Gen3 (`wifi_omnipy_v105C`) 2×4 `J5` analog connector, jumper each DAC output directly to its matching ADC input:

| Board J5 Label | DAC Output (STM32 Pin) | Jumper | ADC Input (STM32 Pin) | GUI Channel |
|---|---|---|---|---|
| **DAC0 ↔ ADC0** | `J5` Pin 2 (`PA5` / `DAC_OUT2`) | ──► | `J5` Pins 5–6 (`PC0` / `ADC1_IN10`) | **CH0** (Blue trace) |
| **DAC1 ↔ ADC1** | `J5` Pins 4 & 7 (`PA4` / `DAC_OUT1`) | ──► | `J5` Pin 8 (`PC1` / `ADC2_IN11`) | **CH1** (Orange trace) |

*(An optional **J5 2x4 Map** toggle in the GUI toolbar switches between board J5 silkscreen order and raw STM32 peripheral numbering `DAC1=PA4` / `DAC2=PA5`.)*

---

## Features

- **Dual Independent Signal Generators (`CH0 / DAC0` & `CH1 / DAC1`)**:
  - Hardware 50 kHz TIM6 DDS: **Sine**, **Square / PWM** (0.1%–99.9% duty), **Triangle**, **Sawtooth**, **Reverse Sawtooth**, **Precision 12-bit DC**, and **Custom 256-Point Arbitrary Waveform (LUT)**.
  - Frequency (`0.1 Hz – 15 kHz` logarithmic slider + quick presets), Amplitude (`0.00 – 3.30 Vpp`), DC Offset (`0.00 – 3.30 V`), Phase (`0° – 359.9°`), and Continuous / Timed Duration.
  - **Interactive 256-Point LUT Editor**: freehand mouse waveform drawing, built-in math presets (`ECG`, `Harmonic`, `Sinc`, `Exp Decay`, `AM Burst`, `Chirp`, `Gaussian`, `Staircase`), smooth/invert/normalize transforms, and CSV load/save.
  - **Quick Dual-Channel Presets**: `Sine + Square`, `90° Quadrature (X-Y Circle)`, `3:2 Lissajous Knot`, `ECG + Triangle`, `Dual DC`.
- **Live Dual-Channel Oscilloscope, FFT Spectrum & X-Y Lissajous Analyzer**:
  - Synchronized dual-channel ADC burst capture (`256 pairs/frame`, up to `100 kHz/ch`) or single-channel (`512 pts/frame`, up to `200 kHz`).
  - Software Rising/Falling edge trigger (`Shift+Click` inside the plot to set trigger level), interactive crosshair readout (`t`, `ADC0`, `ADC1`, `ΔV`), Auto-Y scaling, CSV export, and PNG screenshot capture.
  - Real-time **Radix-2 Hann-windowed FFT Spectrum Analyzer** (`dBV`) with peak frequency estimation.
  - Real-time **X-Y Lissajous Plot** (`ADC0` vs `ADC1`).
  - Live measurements: `Vpp`, `Mean (DC)`, `Vrms (AC)`, `Min/Max`, sub-sample interpolated frequency, FFT peak frequency, capture FPS, and STM32 die temperature.
- **Automated Dual-Channel Loopback Self-Test**:
  - One-click 5-point DC linearity + simultaneous AC DDS frequency/amplitude verification across both `DAC0 → ADC0` and `DAC1 → ADC1`.
- **Light & Dark Themes**:
  - Clean **Light Theme by default**, with instant toggle to Dark Theme (persisted via `QSettings`).

---

## Build & Run

### Linux (Makefile / qmake6 or qmake)
```bash
make
./bin/signal_generator_gui
# Or auto-connect to a board:
./bin/signal_generator_gui --connect zudp://192.168.0.8:15555 --preset sine-square
```

### Cross-Platform (CMake — Linux & Windows MSVC/MinGW)
```bash
cmake -S . -B build_cmake
cmake --build build_cmake -j
./build_cmake/signal_generator_gui
```

### Command-Line Options
```text
--connect <uri>     Auto-connect (e.g. zudp://192.168.0.8:15555, ztcp://..., /dev/ttyACM0)
--preset <name>     Apply preset on connect: sine-square | quad | lissajous | ecg | dc
--verify-loopback   Run automated dual-channel DAC->ADC loopback self-test on connect
--exit-on-done      Exit automatically after --verify-loopback (exit 0 on PASS)
--screenshot <png>  Save rendered GUI screenshot after live capture
--dark              Launch in Dark Theme (Light Theme is default)
--smoke-test        Initialize GUI widgets and exit cleanly
```

---

## License

MIT License — see [`LICENSE`](LICENSE).
