# OmniPy RT Gen3 — Tools Setup (`tools/`)

One-command installation scripts that install **all** host compilers, build tools, debuggers, ARM cross-compiler, and Qt6 GUI libraries required by `omnipy_rt_gen3` on **Linux / macOS** or **Windows**.

---

## Quick Run

### Linux (Ubuntu / Debian / Fedora / Arch / openSUSE) & macOS
```bash
./tools/install_tools.sh
```

### Windows 10 / 11 (Command Prompt or PowerShell)
```bat
tools\install_tools.bat
```

---

## What Gets Installed

| Component | Linux / macOS (`install_tools.sh`) | Windows (`install_tools.bat`) | Used By |
|---|---|---|---|
| **C / C++ Toolchain & Build** | `gcc`, `g++`, `make`, `cmake`, `git`, `curl`, `xz`, `pkg-config` | `Git.Git`, `Kitware.CMake`, MSYS2 UCRT64 `gcc`, `g++`, `make`, `ninja`, `pkgconf` | `user_transparent_lib`, `user_transparent_app`, `omni_sjtag_openocd`, `virtual_board/tools`, `cli_jtag` |
| **Python 3** | `python3`, `python3-pip` | `Python.Python.3.12` (via `winget`) | `run_mpy.py`, `flir_capture.py`, `stm32_remote_jtag.py` |
| **ARM Cortex-M4 Cross-Compiler** | `arm-none-eabi-gcc` & `binutils` (or local `./virtual_board/toolchain/` with `--local-arm`) | `Arm.GnuArmEmbeddedToolchain` (via `winget`) | `virtual_board/led_blink`, `led_relay_buzzer`, `freertos_led_relay_buzzer` |
| **JTAG / SWD Debuggers** | `openocd`, `gdb-multiarch` / `arm-none-eabi-gdb`, `stlink-tools` | MSYS2 `openocd`, `gdb-multiarch`, `stlink` | `user_transparent_app/jtag/omni_sjtag_openocd` & physical ST-LINK flashing |
| **Qt6 GUI Toolkit** | `qt6-base-dev` & `qmake6` (auto-falls back to Qt5 if Qt6 is unavailable) | MSYS2 `mingw-w64-ucrt-x86_64-qt6-base` (`qmake6`) | `user_transparent_app/jtag/omni_jtag_programmer_gui` |
| **USB-CDC Permissions (Linux)** | Adds udev rule `/etc/udev/rules.d/99-omnipy.rules` (`2429:0041`) and adds user to `dialout`/`uucp` | Native Windows USB-CDC driver (`COM*`) | Direct USB-C connection without `sudo` |

---

## Script Options

### `tools/install_tools.sh`
```bash
./tools/install_tools.sh              # Install all tools (default)
./tools/install_tools.sh --build      # Install all tools, then run make test, make all & make jtag-gui
./tools/install_tools.sh --no-qt      # Skip Qt6 GUI development packages (headless/CI setups)
./tools/install_tools.sh --no-arm     # Skip ARM GCC, OpenOCD, GDB, and ST-LINK packages
./tools/install_tools.sh --local-arm  # Install ARM GCC locally into virtual_board/toolchain/ (zero-sudo)
./tools/install_tools.sh --check      # Check current tool status & versions without installing
./tools/install_tools.sh -y           # Non-interactive install (no confirmation prompt)
```

### `tools/install_tools.bat`
```bat
tools\install_tools.bat               REM Install all tools (default)
tools\install_tools.bat --build       REM Install all tools and build user_transparent_lib (CMake)
tools\install_tools.bat --no-qt       REM Skip MSYS2 Qt6 packages
tools\install_tools.bat --no-arm      REM Skip Arm GNU Toolchain, OpenOCD, GDB, and ST-LINK
tools\install_tools.bat --check       REM Check installed tool paths without installing
```

> **Windows Note:** After `tools\install_tools.bat` completes, open a **new** Command Prompt, PowerShell, or **MSYS2 UCRT64** terminal so the updated User `PATH` takes effect.

---

## Alternative: Zero-Sudo Local ARM Toolchain Only

If you only want to compile `virtual_board/` STM32F429 firmware samples on Linux/macOS without `sudo`, you can also use [`../virtual_board/setup_tools.sh`](../virtual_board/setup_tools.sh):
```bash
cd virtual_board
source setup_tools.sh
```
