#!/usr/bin/env bash
# ==============================================================================
# OmniPy RT Gen3 (omnipy_rt_gen3) — All-in-One Linux / macOS Tool Installer
# ==============================================================================
# Installs all host compilers, build tools, Python, Arm GNU Toolchain
# (arm-none-eabi-gcc), OpenOCD, GDB, ST-LINK tools, and Qt6 development
# packages required to build and use every component in omnipy_rt_gen3.
#
# Usage:
#   ./tools/install_tools.sh              # Install all tools (default)
#   ./tools/install_tools.sh --build      # Install all tools and build the repo
#   ./tools/install_tools.sh --no-qt      # Skip Qt6 GUI development packages
#   ./tools/install_tools.sh --no-arm     # Skip ARM GCC / OpenOCD / ST-LINK
#   ./tools/install_tools.sh --local-arm  # Install ARM GCC locally (no sudo)
#   ./tools/install_tools.sh --check      # Check installed tools without changes
#   ./tools/install_tools.sh -y           # Non-interactive install
#   ./tools/install_tools.sh --help       # Show this help
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

INSTALL_QT=1
INSTALL_ARM=1
LOCAL_ARM=0
RUN_BUILD=0
CHECK_ONLY=0
ASSUME_YES=0

usage() {
    cat <<'EOF'
OmniPy RT Gen3 — Linux / macOS Tool Installer

Usage:
  ./tools/install_tools.sh [OPTIONS]

Options:
  (no options)   Install all required tools (C/C++, CMake, Python 3, ARM GCC,
                 OpenOCD, GDB, ST-LINK tools, Qt6 dev) and USB-CDC permissions.
  --build        Also build & test the repository after installing tools.
  --no-qt        Skip Qt6 development packages (Qt Mass Programmer GUI).
  --no-arm       Skip ARM Cortex-M4 toolchain, OpenOCD, GDB, and ST-LINK tools.
  --local-arm    Install Arm GNU Toolchain locally into virtual_board/toolchain/
                 using virtual_board/setup_tools.sh instead of OS packages.
  --check        Check current tool status without installing anything.
  -y, --yes      Run non-interactively without confirmation prompts.
  -h, --help     Show this help message.
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build)     RUN_BUILD=1; shift ;;
        --no-qt)     INSTALL_QT=0; shift ;;
        --no-arm)    INSTALL_ARM=0; shift ;;
        --local-arm) LOCAL_ARM=1; shift ;;
        --check)     CHECK_ONLY=1; shift ;;
        -y|--yes)    ASSUME_YES=1; shift ;;
        -h|--help)   usage; exit 0 ;;
        *)
            echo "ERROR: Unknown option: $1" >&2
            echo "Run './tools/install_tools.sh --help' for usage." >&2
            exit 2
            ;;
    esac
done

SUDO=""
if [[ "$(id -u)" -ne 0 ]]; then
    if command -v sudo >/dev/null 2>&1; then
        SUDO="sudo"
    fi
fi

print_banner() {
    echo "========================================================================"
    echo "  OmniPy RT Gen3 (omnipy_rt_gen3) — Tool Setup"
    echo "  Repository : ${REPO_ROOT}"
    echo "  Platform   : $(uname -s) $(uname -m)"
    echo "========================================================================"
}

check_cmd() {
    local label="$1"
    shift
    local found=""
    local c
    for c in "$@"; do
        if command -v "$c" >/dev/null 2>&1; then
            found="$c"
            break
        fi
    done

    if [[ -n "$found" ]]; then
        local ver=""
        IFS= read -r ver < <("$found" --version 2>&1 || true) || true
        printf "  [OK]      %-22s : %s (%s)\n" "$label" "$(command -v "$found")" "$ver"
        return 0
    else
        printf "  [MISSING] %-22s : not found (%s)\n" "$label" "$*"
        return 1
    fi
}

verify_tools() {
    echo ""
    echo "Tool Verification Summary:"
    echo "------------------------------------------------------------------------"
    # Include local virtual_board ARM toolchain in lookup if present
    local local_arm_bin="${REPO_ROOT}/virtual_board/toolchain/arm-gnu-toolchain/bin"
    if [[ -d "${local_arm_bin}" ]]; then
        export PATH="${local_arm_bin}:${PATH}"
    fi

    local missing=0
    check_cmd "C Compiler" gcc cc clang || missing=$((missing + 1))
    check_cmd "C++ Compiler" g++ c++ clang++ || missing=$((missing + 1))
    check_cmd "GNU Make" make || missing=$((missing + 1))
    check_cmd "CMake" cmake || missing=$((missing + 1))
    check_cmd "Git" git || missing=$((missing + 1))
    check_cmd "Python 3" python3 || missing=$((missing + 1))

    if [[ "${INSTALL_ARM}" -eq 1 ]]; then
        check_cmd "ARM GCC" arm-none-eabi-gcc || missing=$((missing + 1))
        check_cmd "OpenOCD" openocd || missing=$((missing + 1))
        check_cmd "ARM/Multiarch GDB" gdb-multiarch arm-none-eabi-gdb gdb || missing=$((missing + 1))
        check_cmd "ST-LINK Flash" st-flash || true
    fi

    if [[ "${INSTALL_QT}" -eq 1 ]]; then
        check_cmd "Qt qmake" qmake6 qmake || missing=$((missing + 1))
    fi
    echo "------------------------------------------------------------------------"
    return "$missing"
}

detect_pkg_manager() {
    local os
    os="$(uname -s)"
    if [[ "$os" == "Darwin" ]]; then
        if command -v brew >/dev/null 2>&1; then
            echo "brew"
        else
            echo "macos-no-brew"
        fi
        return 0
    fi

    if command -v apt-get >/dev/null 2>&1; then
        echo "apt"
    elif command -v dnf >/dev/null 2>&1; then
        echo "dnf"
    elif command -v pacman >/dev/null 2>&1; then
        echo "pacman"
    elif command -v zypper >/dev/null 2>&1; then
        echo "zypper"
    else
        echo "unknown"
    fi
}

install_apt() {
    local pkgs=(
        build-essential
        cmake
        git
        curl
        xz-utils
        pkg-config
        python3
        python3-pip
    )

    if [[ "${INSTALL_ARM}" -eq 1 ]]; then
        if [[ "${LOCAL_ARM}" -eq 0 ]]; then
            pkgs+=(gcc-arm-none-eabi binutils-arm-none-eabi)
        fi
        pkgs+=(openocd gdb-multiarch stlink-tools)
    fi

    echo "[1/3] Updating apt package index..."
    ${SUDO} apt-get update

    if [[ "${INSTALL_QT}" -eq 1 ]]; then
        if apt-cache show qt6-base-dev >/dev/null 2>&1; then
            pkgs+=(qt6-base-dev)
            if apt-cache show qmake6 >/dev/null 2>&1; then
                pkgs+=(qmake6)
            fi
        else
            echo "[INFO] qt6-base-dev unavailable in apt; falling back to Qt5 (qtbase5-dev)."
            pkgs+=(qtbase5-dev qt5-qmake)
        fi
    fi

    echo "[2/3] Installing packages via apt-get: ${pkgs[*]}"
    DEBIAN_FRONTEND=noninteractive ${SUDO} apt-get install -y "${pkgs[@]}"
}

install_dnf() {
    local pkgs=(
        gcc
        gcc-c++
        make
        cmake
        git
        curl
        xz
        pkgconf-pkg-config
        python3
        python3-pip
    )

    if [[ "${INSTALL_ARM}" -eq 1 ]]; then
        if [[ "${LOCAL_ARM}" -eq 0 ]]; then
            pkgs+=(arm-none-eabi-gcc-cs arm-none-eabi-binutils)
        fi
        pkgs+=(openocd gdb stlink)
    fi

    if [[ "${INSTALL_QT}" -eq 1 ]]; then
        pkgs+=(qt6-qtbase-devel)
    fi

    echo "[1/3] Installing packages via dnf: ${pkgs[*]}"
    ${SUDO} dnf install -y "${pkgs[@]}"
}

install_pacman() {
    local pkgs=(
        base-devel
        cmake
        git
        curl
        xz
        pkgconf
        python
        python-pip
    )

    if [[ "${INSTALL_ARM}" -eq 1 ]]; then
        if [[ "${LOCAL_ARM}" -eq 0 ]]; then
            pkgs+=(arm-none-eabi-gcc arm-none-eabi-binutils)
        fi
        pkgs+=(arm-none-eabi-gdb openocd stlink)
    fi

    if [[ "${INSTALL_QT}" -eq 1 ]]; then
        pkgs+=(qt6-base)
    fi

    echo "[1/3] Installing packages via pacman: ${pkgs[*]}"
    ${SUDO} pacman -Sy --needed --noconfirm "${pkgs[@]}"
}

install_zypper() {
    local pkgs=(
        gcc
        gcc-c++
        make
        cmake
        git
        curl
        xz
        pkg-config
        python3
        python3-pip
    )

    if [[ "${INSTALL_ARM}" -eq 1 ]]; then
        if [[ "${LOCAL_ARM}" -eq 0 ]]; then
            pkgs+=(cross-arm-none-gcc cross-arm-none-binutils)
        fi
        pkgs+=(openocd gdb stlink)
    fi

    if [[ "${INSTALL_QT}" -eq 1 ]]; then
        pkgs+=(qt6-base-devel)
    fi

    echo "[1/3] Installing packages via zypper: ${pkgs[*]}"
    ${SUDO} zypper --non-interactive install -y "${pkgs[@]}"
}

install_brew() {
    local pkgs=(cmake git curl xz pkg-config python3)
    if [[ "${INSTALL_ARM}" -eq 1 ]]; then
        pkgs+=(openocd stlink)
    fi
    if [[ "${INSTALL_QT}" -eq 1 ]]; then
        pkgs+=(qt@6)
    fi

    echo "[1/3] Installing packages via Homebrew: ${pkgs[*]}"
    brew install "${pkgs[@]}"

    if [[ "${INSTALL_ARM}" -eq 1 && "${LOCAL_ARM}" -eq 0 ]]; then
        echo "[2/3] Installing Arm GNU Toolchain cask..."
        brew install --cask gcc-arm-embedded
    fi
}

configure_linux_usb_permissions() {
    [[ "$(uname -s)" == "Linux" ]] || return 0
    [[ -n "${SUDO}" || "$(id -u)" -eq 0 ]] || return 0

    echo "[3/3] Configuring Linux USB-CDC serial permissions for OmniPy RT Gen3..."
    local udev_file="/etc/udev/rules.d/99-omnipy.rules"
    local rule='SUBSYSTEM=="tty", ATTRS{idVendor}=="2429", ATTRS{idProduct}=="0041", MODE="0666", SYMLINK+="omnipy_cdc%n"'
    if [[ -d "/etc/udev/rules.d" ]]; then
        if [[ ! -f "${udev_file}" ]] || ! grep -q '2429' "${udev_file}" 2>/dev/null; then
            printf "# OmniPy RT Gen3 USB-CDC Serial Port\n%s\n" "${rule}" | ${SUDO} tee "${udev_file}" >/dev/null
            ${SUDO} udevadm control --reload-rules 2>/dev/null || true
            ${SUDO} udevadm trigger 2>/dev/null || true
            echo "  Installed udev rule: ${udev_file}"
        else
            echo "  udev rule already present: ${udev_file}"
        fi
    fi

    local serial_group=""
    if getent group dialout >/dev/null 2>&1; then
        serial_group="dialout"
    elif getent group uucp >/dev/null 2>&1; then
        serial_group="uucp"
    fi

    local target_user="${SUDO_USER:-${USER:-}}"
    if [[ -n "${serial_group}" && -n "${target_user}" && "${target_user}" != "root" ]]; then
        if ! id -nG "${target_user}" | tr ' ' '\n' | grep -qx "${serial_group}"; then
            ${SUDO} usermod -aG "${serial_group}" "${target_user}"
            echo "  Added '${target_user}' to group '${serial_group}' (log out/in to take effect)."
        else
            echo "  User '${target_user}' is already in group '${serial_group}'."
        fi
    fi
}

main() {
    print_banner

    if [[ "${CHECK_ONLY}" -eq 1 ]]; then
        verify_tools || true
        exit 0
    fi

    local pm
    pm="$(detect_pkg_manager)"
    echo "Detected package manager: ${pm}"

    if [[ "${pm}" == "unknown" ]]; then
        echo "ERROR: Unsupported Linux distribution (apt, dnf, pacman, zypper not found)." >&2
        echo "Please install: gcc, g++, make, cmake, git, curl, xz, python3, arm-none-eabi-gcc, openocd, gdb, qt6." >&2
        exit 1
    elif [[ "${pm}" == "macos-no-brew" ]]; then
        echo "ERROR: Homebrew is not installed. Install it from https://brew.sh and re-run this script." >&2
        exit 1
    fi

    if [[ "${pm}" != "brew" && "$(id -u)" -ne 0 && -z "${SUDO}" ]]; then
        echo "ERROR: Root privileges or 'sudo' are required to install system packages." >&2
        echo "       Tip: For zero-sudo ARM GCC only, run: source virtual_board/setup_tools.sh" >&2
        exit 1
    fi

    if [[ "${ASSUME_YES}" -eq 0 ]]; then
        echo ""
        echo "This script will install OmniPy RT Gen3 development tools using '${pm}':"
        echo "  - Core C/C++ build toolchain (gcc, g++, make, cmake, git, curl, python3)"
        [[ "${INSTALL_ARM}" -eq 1 ]] && echo "  - ARM STM32F429 toolchain & debuggers (arm-none-eabi-gcc, openocd, gdb, stlink)"
        [[ "${INSTALL_QT}" -eq 1 ]]  && echo "  - Qt6 development libraries & qmake (for omni_jtag_programmer_gui)"
        echo ""
        read -r -p "Proceed with installation? [Y/n] " reply
        case "${reply:-Y}" in
            [Yy]|[Yy][Ee][Ss]|"") ;;
            *) echo "Aborted."; exit 0 ;;
        esac
    fi

    case "${pm}" in
        apt)    install_apt ;;
        dnf)    install_dnf ;;
        pacman) install_pacman ;;
        zypper) install_zypper ;;
        brew)   install_brew ;;
    esac

    if [[ "${INSTALL_ARM}" -eq 1 && "${LOCAL_ARM}" -eq 1 ]]; then
        echo "[INFO] Installing local Arm GNU Toolchain via virtual_board/setup_tools.sh..."
        bash "${REPO_ROOT}/virtual_board/setup_tools.sh"
    fi

    configure_linux_usb_permissions

    verify_tools || true

    if [[ "${RUN_BUILD}" -eq 1 ]]; then
        echo ""
        echo "Building & testing OmniPy RT Gen3 host suite..."
        make -C "${REPO_ROOT}" test
        make -C "${REPO_ROOT}" all
        if [[ "${INSTALL_QT}" -eq 1 ]]; then
            make -C "${REPO_ROOT}" jtag-gui
            make -C "${REPO_ROOT}" flir-gui
        fi
        echo "Build & test complete!"
    fi

    echo ""
    echo "All done! Quick verification commands:"
    echo "  cd \"${REPO_ROOT}\""
    echo "  make test            # Build user_transparent_lib & run loopback tests"
    echo "  make all             # Build all C apps, OpenOCD bridge & JTAG CLI tools"
    if [[ "${INSTALL_QT}" -eq 1 ]]; then
        echo "  make jtag-gui        # Build Qt6 JTAG/SWD Mass Programmer GUI"
        echo "  make flir-gui        # Build Qt6 FLIR Lepton Live Thermal Camera GUI (SPI3+I2C1)"
    fi
    if [[ "${INSTALL_ARM}" -eq 1 ]]; then
        echo "  make -C virtual_board/freertos_led_relay_buzzer all"
    fi
}

main "$@"
