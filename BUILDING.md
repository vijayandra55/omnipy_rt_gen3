# Build Tools & Compilation Prerequisites — OmniPy RT Gen3 (`omnipy_rt_gen3`)

This guide lists every compiler, build system, library, and helper tool required to compile each component of **OmniPy RT Gen3** on **Linux**, **macOS**, and **Windows**.

> **Quickest way to install everything automatically:**
> - **Linux / macOS:** `./tools/install_tools.sh`
> - **Windows 10 / 11:** `tools\install_tools.bat`
>
> See [`tools/README.md`](tools/README.md) for installer flags (`--no-qt`, `--no-arm`, `--local-arm`, `--check`, `--build`).

---

## 1. Tools Required by Component

You only need the tools for the components you plan to compile:

| Component | Repository Path / Make Target | Required Tools to Compile | External Library Dependencies |
|---|---|---|---|
| **Host C11 SDK & Loopback Tests** | `user_transparent_lib/` (`make lib`, `make test`) | C11 compiler (`gcc`, `clang`, or MSVC), `ar`, **GNU Make** *or* **CMake ≥ 3.12** | **None** (standard libc + POSIX `pthreads`/`libm` on Linux/macOS, or `ws2_32` on Windows) |
| **17 Host C CLI Applications** | `user_transparent_app/` (`make apps`) | C11 compiler (`gcc` or `clang`), `ar`, **GNU Make** | **None** (links `libomni_transparent.a`, `pthreads`/`libm` or `ws2_32`) |
| **OpenOCD / GDB SWD & JTAG Bridge** | `user_transparent_app/jtag/omni_sjtag_openocd/` (`make openocd-bridge`) | C11 compiler (`gcc` or `clang`), **GNU Make** | **None** (links `libomni_transparent.a`, `pthreads`/`libm` or `ws2_32`) |
| **Standalone STM32 CLI Programmer** | `user_transparent_app/jtag_programmer/stm32/cli/` (`make -C ... cli`) | C11 compiler (`gcc`, `clang`, or MSVC), **GNU Make** *or* **CMake ≥ 3.16** | **None** (self-contained bundled C11 library) |
| **Remote JTAG & Boundary Scan C++ CLIs** | `virtual_board/tools/`, `virtual_board/cli_jtag/` (`make tools`) | C++17 compiler (`g++` or `clang++`), `ar`, **GNU Make** | **None** (`pthreads` on Linux/macOS, `ws2_32` on Windows) |
| **6 Desktop Qt GUI Applications** | `jtag-gui`, `stm32-prog`, `flir-gui`, `serial-gui`, `siggen-gui`, `board-demo-gui` | C11 + C++17 compilers (`gcc`/`g++`, `clang`/`clang++`, or MSVC), **Qt 6** *(recommended)* or **Qt 5** (`Core`, `Gui`, `Widgets`, `moc`), and **either** `qmake6`/`qmake` + **GNU Make** **or** **CMake ≥ 3.16** (+ `Make`/`Ninja`/Visual Studio) | **Qt Base / Widgets only** (no extra Qt add-on modules required; C11 SDK is bundled inside each GUI folder) |
| **STM32F429 Bare-Metal & FreeRTOS Firmware** | `virtual_board/led_blink/`, `led_relay_buzzer/`, `freertos_led_relay_buzzer/`, `cli_jtag/example/led_blink/` | **Arm GNU Toolchain** (`arm-none-eabi-gcc`, `objcopy`, `objdump`, `size`, `nm`) + **GNU Make** *(not needed on Windows when using `freertos_led_relay_buzzer/compile.bat`)* | **None** (freestanding `-nostdlib`; FreeRTOS V10.3.1 kernel is bundled) |

---

## 2. Complete Tool Reference

### Core Compilation Tools

| Tool | Standard / Version | Used For | Required? |
|---|---|---|---|
| **C Compiler** (`gcc`, `clang`, or MSVC `cl.exe`) | **C11** (`-std=c11`) | `user_transparent_lib`, all C CLI apps, `omni_sjtag_bridge`, bundled C drivers inside Qt GUIs | **Yes** (for all host C/GUI builds) |
| **C++ Compiler** (`g++`, `clang++`, or MSVC `cl.exe`) | **C++17** (`-std=c++17`) | All 6 Qt GUI apps, `virtual_board/tools` (`stm32_remote_jtag`), `virtual_board/cli_jtag` | **Yes** (for Qt GUIs & C++ JTAG CLI tools) |
| **GNU Binutils (`ar`)** | Standard host binutils | Archiving static libraries (`libomni_transparent.a`, `libjlayer_client.a`) | **Yes** (for Makefile builds) |
| **GNU Make** (`make`) | 3.81+ | Top-level `Makefile`, `user_transparent_lib`, `user_transparent_app`, `virtual_board` firmware & tools | **Yes** (for all `Makefile` targets) |
| **CMake** (`cmake`) | **≥ 3.12** (`user_transparent_lib`)<br>**≥ 3.16** (Qt GUIs & STM32 CLI) | Cross-platform Linux/macOS/Windows builds of `user_transparent_lib`, the 6 Qt GUIs, and `stm32_programmer_cli` | Optional on Linux if using `make`/`qmake`; **recommended on Windows** |
| **Qt 6 or Qt 5 Base Development Kit** (`qmake6`/`qmake`, `moc`, `QtWidgets`) | **Qt 6** (preferred) or **Qt 5** | Building the 6 desktop GUI applications (`jtag-gui`, `stm32-prog`, `flir-gui`, `serial-gui`, `siggen-gui`, `board-demo-gui`) | Only needed for **Qt GUI apps** |
| **Arm GNU Toolchain** (`arm-none-eabi-gcc` & binutils) | GCC with Cortex-M4 (`-mcpu=cortex-m4 -mthumb`, `gnu11`); `14.2.rel1` tested | Cross-compiling STM32F429 bare-metal and FreeRTOS firmware samples in `virtual_board/` (`.elf`, `.bin`, `.hex`, `.lss`, `.sym`) | Only needed for **STM32F429 firmware** |
| **Ninja** (`ninja`) *(optional)* | Any recent | Faster alternative CMake build generator (installed by `tools\install_tools.bat` on Windows) | Optional |
| **Git** (`git`) | Any recent | Cloning and updating the repository | Optional (for source checkout) |
| **Archive/Download Utilities** (`curl` or `wget`, `tar`, `xz`) | Standard POSIX | Used by `virtual_board/setup_tools.sh` to download and extract the local Arm GNU Toolchain | Only needed for `virtual_board/setup_tools.sh` |

### Optional Runtime, Flashing & Debugging Tools *(Not Required to Compile)*

These tools are not needed to compile the source code, but are used to flash, debug, or run helper scripts against hardware or the Omnipy RT Emulator:

| Tool | Purpose |
|---|---|
| **Python 3** (`python3` / `python`) | Running `virtual_board/tools/stm32_remote_jtag.py`, `virtual_board/micropython_samples/run_mpy.py`, and `virtual_board/flir_wifi_capture/flir_capture.py` (standard library only for Wi-Fi workflows) |
| **Python `pyserial`** *(optional pip package)* | Only needed for USB-CDC (`--usb`) / console (`--console`) modes in `run_mpy.py` and for `virtual_board/micropython_samples/rs485/rs485_host_peer.py` |
| **Python `Pillow`** *(optional pip package)* | Only needed for `.png` export in `virtual_board/flir_wifi_capture/flir_capture.py` (`.ppm` and `.csv` require no external packages) |
| **OpenOCD** (`0.12.0+`) | Connecting stock OpenOCD to `omni_sjtag_bridge` for wireless/USB SWD & JTAG debugging |
| **GDB** (`gdb-multiarch` or `arm-none-eabi-gdb`) | Interactive source-level debugging over OpenOCD or `omni_sjtag_bridge --gdb-port 3333` |
| **ST-LINK Tools** (`st-flash` / `stlink-tools`) | Flashing compiled STM32F429 `.bin` firmware to physical hardware over a USB ST-LINK/V2.1 probe |

---

## 3. Installing the Build Tools

### Option A: Automated One-Command Installers (Recommended)

- **Linux (Ubuntu / Debian / Fedora / Arch / openSUSE) & macOS (Homebrew):**
  ```bash
  ./tools/install_tools.sh              # Install all tools + Linux USB-CDC udev rule
  ./tools/install_tools.sh --no-qt      # Skip Qt6 GUI packages (headless / CLI only)
  ./tools/install_tools.sh --no-arm     # Skip ARM GCC, OpenOCD, GDB, and ST-LINK
  ./tools/install_tools.sh --local-arm  # Install ARM GCC locally without sudo into virtual_board/toolchain/
  ```

- **Windows 10 / 11 (Command Prompt or PowerShell, requires `winget`):**
  ```bat
  tools\install_tools.bat               REM Installs Git, CMake, Python 3, MSYS2 UCRT64 (GCC/G++/Make/Ninja/Qt6/OpenOCD/GDB), and Arm GNU Toolchain
  tools\install_tools.bat --no-qt       REM Skip MSYS2 Qt6 packages
  tools\install_tools.bat --no-arm      REM Skip Arm GNU Toolchain, OpenOCD, GDB, and ST-LINK
  ```
  > After running `tools\install_tools.bat`, open a **new** Command Prompt, PowerShell, or **MSYS2 UCRT64** terminal so the updated `PATH` takes effect.

- **Zero-Root / Zero-Admin Local ARM GCC Only (for `virtual_board/` STM32 firmware):**
  - Linux / macOS:
    ```bash
    cd virtual_board
    source setup_tools.sh
    ```
  - Windows:
    ```bat
    cd virtual_board
    setup_tools.bat
    ```

---

### Option B: Manual Installation by Operating System

#### Ubuntu / Debian / Windows WSL2
```bash
sudo apt-get update
# Core C/C++ build tools & CMake
sudo apt-get install -y build-essential cmake git pkg-config curl xz-utils python3

# Qt6 GUI toolkit (or fallback: qtbase5-dev qt5-qmake)
sudo apt-get install -y qt6-base-dev qmake6

# STM32F429 ARM cross-compiler & optional debuggers
sudo apt-get install -y gcc-arm-none-eabi binutils-arm-none-eabi openocd gdb-multiarch stlink-tools
```

#### Fedora / RHEL
```bash
sudo dnf install -y gcc gcc-c++ make cmake git pkgconf-pkg-config curl xz python3 \
    qt6-qtbase-devel \
    arm-none-eabi-gcc-cs arm-none-eabi-binutils openocd gdb stlink
```

#### Arch Linux
```bash
sudo pacman -Sy --needed base-devel cmake git pkgconf curl xz python \
    qt6-base \
    arm-none-eabi-gcc arm-none-eabi-binutils arm-none-eabi-gdb openocd stlink
```

#### openSUSE
```bash
sudo zypper install -y gcc gcc-c++ make cmake git pkg-config curl xz python3 \
    qt6-base-devel \
    cross-arm-none-gcc cross-arm-none-binutils openocd gdb stlink
```

#### macOS
1. Install Apple Command Line Tools (`clang`, `clang++`, `make`, `ar`, `git`):
   ```bash
   xcode-select --install
   ```
2. Install remaining tools with [Homebrew](https://brew.sh):
   ```bash
   brew install cmake curl xz pkg-config python3 qt@6 openocd stlink
   brew install --cask gcc-arm-embedded
   ```
   *(If `qmake6` is not automatically in your `PATH`, add Homebrew's `qt@6/bin` directory to `PATH` or pass `-DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)"` to CMake.)*

#### Windows (Manual Setup)
Two native toolchains are supported on Windows:
1. **MSYS2 UCRT64 (Supports both `Makefile` and `CMake` builds, including Qt6 GUIs):**
   - Install [MSYS2](https://www.msys2.org/) and run inside an **MSYS2 UCRT64** shell:
     ```bash
     pacman -Sy --needed make mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
       mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf \
       mingw-w64-ucrt-x86_64-qt6-base \
       mingw-w64-ucrt-x86_64-openocd mingw-w64-ucrt-x86_64-gdb-multiarch
     ```
   - For STM32F429 firmware, install the [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) (`arm-none-eabi`) or run `virtual_board\setup_tools.bat`.
2. **Visual Studio / MSVC + CMake (Supports `user_transparent_lib`, `stm32_programmer_cli`, and all 6 Qt GUIs via CMake):**
   - Install **Visual Studio** (Desktop development with C++ workload) and **CMake ≥ 3.16**.
   - Install **Qt 6 (or Qt 5) for MSVC** and pass `-DCMAKE_PREFIX_PATH="C:\Qt\6.x.x\msvc2022_64"` when configuring CMake.

> **Linux USB-CDC Note:** Compiling requires no special permissions, but connecting to an OmniPy board over USB-CDC without `sudo` requires adding your user to the `dialout` (Debian/Ubuntu/Fedora) or `uucp` (Arch) group and installing a udev rule for VID `2429` / PID `0041` (handled automatically by `./tools/install_tools.sh`).

---

## 4. Verifying Your Tool Setup

Run the built-in checker script (no packages are installed or modified):
- **Linux / macOS:**
  ```bash
  ./tools/install_tools.sh --check
  ```
- **Windows:**
  ```bat
  tools\install_tools.bat --check
  ```

Or check individual tool versions manually:
```bash
gcc --version
g++ --version
make --version
cmake --version
qmake6 --version || qmake --version
arm-none-eabi-gcc --version
```

---

## 5. Quick Compilation Commands

### Top-Level `Makefile` Targets (Linux, macOS, or Windows MSYS2 UCRT64)
```bash
make test             # Build user_transparent_lib (.a / .so) & run loopback tests
make lib              # Build user_transparent_lib only
make apps             # Build all 17 C CLI applications in user_transparent_app/
make openocd-bridge   # Build OpenOCD/GDB SWD/JTAG bridge (omni_sjtag_bridge)
make tools            # Build C++17 virtual_board/tools & virtual_board/cli_jtag
make all              # Build lib + apps + openocd-bridge + tools

# Self-contained Qt6 / Qt5 Desktop GUIs (require Qt Base / Widgets):
make jtag-gui         # JTAG/SWD Mass Programmer & SPI Flash Vault GUI
make stm32-prog       # STM32 JTAG/SWD Programmer (CLI + Qt GUI)
make flir-gui         # Live FLIR Lepton Thermal Camera GUI
make serial-gui       # STM32F4 UART / RS485 HyperTerminal GUI
make siggen-gui       # Dual-Channel Signal Generator & ADC Oscilloscope GUI
make board-demo-gui   # Board Dance & I/O Showcase GUI (LEDs, Relay K1, Buzzer)

make clean            # Remove host build artifacts
```

### Cross-Platform CMake Builds (Linux, macOS, Windows MSVC / MinGW)
```bash
# Host C11 SDK library
cmake -S user_transparent_lib -B build_lib
cmake --build build_lib

# Example: Build any of the 6 self-contained Qt GUIs with CMake
cmake -S user_transparent_app/flir_lepton/gui -B build_flir_gui
cmake --build build_flir_gui
```
*(The same CMake pattern works for `user_transparent_app/jtag/omni_jtag_programmer_gui`, `user_transparent_app/jtag_programmer/stm32/gui`, `user_transparent_app/jtag_programmer/stm32/cli`, `user_transparent_app/serial_terminal_gui`, `user_transparent_app/signal_generator_gui`, and `user_transparent_app/board_demo_gui`.)*

### STM32F429 Firmware Samples (`virtual_board/`)
- **Linux / macOS:**
  ```bash
  make -C virtual_board/led_blink all
  make -C virtual_board/led_relay_buzzer all
  make -C virtual_board/freertos_led_relay_buzzer all
  make -C virtual_board/cli_jtag/example/led_blink all
  ```
  *(To use a custom ARM toolchain path, pass `TOOLCHAIN=/path/to/bin/arm-none-eabi`.)*

- **Windows (native — no WSL or `make` required for FreeRTOS sample):**
  ```bat
  cd virtual_board\freertos_led_relay_buzzer
  compile.bat
  ```
