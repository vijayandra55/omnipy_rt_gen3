#!/usr/bin/env bash
# ==============================================================================
# setup_tools.sh — Local Open-Source ARM GCC + Remote JTAG Tool Installer & Env
# ==============================================================================
# Designed to be SOURCED so everything installs locally inside this folder
# (no sudo/root required) AND your current terminal PATH is configured right away:
#
#   source setup_tools.sh           # Install (first run) + activate PATH
#   source setup_tools.sh --check   # Check installed tools without downloading
#   source setup_tools.sh --force   # Re-download ARM GCC & rebuild tools/
#
# You can also override the Arm GNU Toolchain version if desired:
#   ARM_GNU_VER=14.2.rel1 source setup_tools.sh
# ==============================================================================

# Detect whether the script is sourced (works in bash and zsh)
_omni_is_sourced=0
if [ -n "${ZSH_VERSION:-}" ]; then
    case "${ZSH_EVAL_CONTEXT:-}" in
        *:file*) _omni_is_sourced=1 ;;
    esac
elif [ -n "${BASH_VERSION:-}" ]; then
    if [ "${BASH_SOURCE[0]}" != "$0" ]; then
        _omni_is_sourced=1
    fi
else
    (return 0 2>/dev/null) && _omni_is_sourced=1
fi

_omni_finish() {
    local rc="${1:-0}"
    unset -f _omni_finish _omni_prepend_path _omni_detect_platform _omni_install_main 2>/dev/null || true
    unset _omni_root _omni_arg _omni_force _omni_check_only _omni_ver 2>/dev/null || true
    if [ "$_omni_is_sourced" -eq 1 ]; then
        unset _omni_is_sourced
        return "$rc"
    else
        unset _omni_is_sourced
        exit "$rc"
    fi
}

_omni_prepend_path() {
    local dir="$1"
    [ -d "$dir" ] || return 0
    case ":$PATH:" in
        *":$dir:"*) ;;
        *) export PATH="$dir:$PATH" ;;
    esac
}

_omni_detect_platform() {
    local os arch
    os="$(uname -s)"
    arch="$(uname -m)"
    case "${os}:${arch}" in
        Linux:x86_64)         echo "x86_64" ;;
        Linux:aarch64|Linux:arm64) echo "aarch64" ;;
        Darwin:arm64)         echo "darwin-arm64" ;;
        Darwin:x86_64)        echo "darwin-x86_64" ;;
        *)                    echo "unsupported:${os}:${arch}" ;;
    esac
}

# Resolve directory containing this script (bash & zsh compatible)
if [ -n "${BASH_VERSION:-}" ]; then
    _omni_root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
elif [ -n "${ZSH_VERSION:-}" ]; then
    eval '_omni_zsh_src="${(%):-%N}"'
    _omni_root="$(cd "$(dirname "$_omni_zsh_src")" && pwd)"
    unset _omni_zsh_src
else
    _omni_root="$(pwd)"
fi

_omni_force=0
_omni_check_only=0
for _omni_arg in "$@"; do
    case "$_omni_arg" in
        --force|-f) _omni_force=1 ;;
        --check|-c) _omni_check_only=1 ;;
        --help|-h)
            echo "Usage: source setup_tools.sh [--check | --force]"
            echo "  (no args) : Download open-source Arm GNU Toolchain into ./toolchain/,"
            echo "              build ./tools/bin/stm32_remote_jtag & ./cli_jtag/bin/cli_jtag,"
            echo "              and export PATH."
            echo "  --check   : Show current tool status without downloading."
            echo "  --force   : Force re-download of Arm GNU Toolchain & rebuild JTAG tools."
            _omni_finish 0
            ;;
    esac
done

_omni_install_main() {
    local root="$1"
    local force="$2"
    local check_only="$3"
    local ver="${ARM_GNU_VER:-14.2.rel1}"
    local tc_base="$root/toolchain"
    local tc_dir="$tc_base/arm-gnu-toolchain"
    local tc_bin="$tc_dir/bin"
    local tools_dir="$root/tools"
    local tools_bin="$tools_dir/bin"
    local cli_jtag_dir="$root/cli_jtag"
    local cli_jtag_bin="$cli_jtag_dir/bin"

    echo "========================================================================"
    echo "  OmniPy STM32F429 SDK — Local Toolchain & Interface Tool Setup"
    echo "  SDK Directory : $root"
    echo "========================================================================"

    # 1. Check essential host utilities
    local missing_host=""
    for cmd in tar make python3; do
        if ! command -v "$cmd" >/dev/null 2>&1; then
            missing_host="$missing_host $cmd"
        fi
    done
    if ! command -v curl >/dev/null 2>&1 && ! command -v wget >/dev/null 2>&1; then
        missing_host="$missing_host curl(or wget)"
    fi
    if ! command -v xz >/dev/null 2>&1; then
        missing_host="$missing_host xz"
    fi

    if [ -n "$missing_host" ]; then
        echo "[WARN] Missing host utilities:$missing_host"
        echo "       Ubuntu/Debian/WSL : sudo apt update && sudo apt install -y build-essential curl xz-utils python3"
        echo "       Fedora            : sudo dnf install -y gcc-c++ make curl xz python3"
        echo "       macOS (Homebrew)  : brew install xz python3"
        if [ "$check_only" -eq 0 ] && [ ! -x "$tc_bin/arm-none-eabi-gcc" ]; then
            echo "[ERROR] Please install the missing host utilities above, then re-run: source setup_tools.sh"
            return 1
        fi
    fi

    # 2. Download & extract Open-Source Arm GNU Toolchain into ./toolchain/arm-gnu-toolchain
    if [ "$force" -eq 1 ] && [ "$check_only" -eq 0 ]; then
        echo "[1/3] --force specified: removing existing local toolchain..."
        rm -rf "$tc_dir"
    fi

    if [ -x "$tc_bin/arm-none-eabi-gcc" ]; then
        echo "[1/3] Local Arm GNU Toolchain already installed: $tc_bin/arm-none-eabi-gcc"
    elif [ "$check_only" -eq 1 ]; then
        echo "[1/3] Local Arm GNU Toolchain NOT installed yet (run: source setup_tools.sh)"
    else
        local plat
        plat="$(_omni_detect_platform)"
        case "$plat" in
            unsupported:*)
                echo "[ERROR] Unsupported host platform: $plat"
                echo "        See README.tools for manual download links from developer.arm.com."
                return 1
                ;;
        esac

        local archive="arm-gnu-toolchain-${ver}-${plat}-arm-none-eabi.tar.xz"
        local url="https://developer.arm.com/-/media/Files/downloads/gnu/${ver}/binrel/${archive}"
        local dl_dir="$tc_base/.downloads"
        local stage_dir="$tc_base/.staging"

        mkdir -p "$dl_dir" || return 1
        echo "[1/3] Downloading Open-Source Arm GNU Toolchain ${ver} (${plat})..."
        echo "      URL : $url"
        echo "      Dest: $tc_dir"

        if command -v curl >/dev/null 2>&1; then
            curl -fL --retry 3 --progress-bar -o "$dl_dir/$archive" "$url" || {
                echo "[ERROR] Download failed! Check your internet connection or see README.tools."
                return 1
            }
        else
            wget -q --show-progress -O "$dl_dir/$archive" "$url" || {
                echo "[ERROR] Download failed! Check your internet connection or see README.tools."
                return 1
            }
        fi

        echo "      Extracting $archive into $tc_dir (this may take 20-40 seconds)..."
        rm -rf "$stage_dir"
        mkdir -p "$stage_dir" || return 1
        if ! tar -xJf "$dl_dir/$archive" -C "$stage_dir"; then
            echo "[ERROR] Failed to extract $dl_dir/$archive"
            rm -rf "$stage_dir"
            return 1
        fi

        local extracted
        extracted="$(find "$stage_dir" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
        if [ -z "$extracted" ] || [ ! -x "$extracted/bin/arm-none-eabi-gcc" ]; then
            echo "[ERROR] Extracted archive did not contain bin/arm-none-eabi-gcc"
            rm -rf "$stage_dir"
            return 1
        fi

        rm -rf "$tc_dir"
        mv "$extracted" "$tc_dir" || return 1
        rm -rf "$stage_dir"
        if [ "${KEEP_TARBALL:-0}" != "1" ]; then
            rm -f "$dl_dir/$archive"
            rmdir "$dl_dir" 2>/dev/null || true
        fi
        echo "      Installed: $tc_bin/arm-none-eabi-gcc"
    fi

    # 3. Build native C++ Remote JTAG tools (tools/bin/stm32_remote_jtag & cli_jtag/bin/cli_jtag)
    if [ "$check_only" -eq 1 ]; then
        if [ -x "$tools_bin/stm32_remote_jtag" ]; then
            echo "[2/3] Native Remote JTAG CLI installed: $tools_bin/stm32_remote_jtag"
        else
            echo "[2/3] Native Remote JTAG CLI not built yet (Python fallback ready: $tools_dir/stm32_remote_jtag.py)"
        fi
        if [ -d "$cli_jtag_dir" ]; then
            if [ -x "$cli_jtag_bin/cli_jtag" ]; then
                echo "      Raw JTAG / BSR CLI installed    : $cli_jtag_bin/cli_jtag"
            else
                echo "      Raw JTAG / BSR CLI not built yet (run: source setup_tools.sh)"
            fi
        fi
    else
        local cxx_bin=""
        if command -v g++ >/dev/null 2>&1; then
            cxx_bin="g++"
        elif command -v clang++ >/dev/null 2>&1; then
            cxx_bin="clang++"
        fi

        if [ "$force" -eq 1 ] || [ ! -x "$tools_bin/stm32_remote_jtag" ]; then
            if [ -n "$cxx_bin" ]; then
                echo "[2/3] Building native C++ Remote JTAG Interface Tool in ./tools ..."
                if (cd "$tools_dir" && make clean >/dev/null 2>&1 && make CXX="$cxx_bin"); then
                    echo "      Built: $tools_bin/stm32_remote_jtag"
                else
                    echo "[WARN] Native C++ build failed — Python 3 fallback remains available:"
                    echo "       python3 $tools_dir/stm32_remote_jtag.py"
                fi
            else
                echo "[2/3] No C++ compiler (g++/clang++) found — skipping native CLI build."
                echo "      Python 3 Remote JTAG tool is ready to use: $tools_dir/stm32_remote_jtag.py"
            fi
        else
            echo "[2/3] Native Remote JTAG CLI already built: $tools_bin/stm32_remote_jtag"
        fi

        if [ -d "$cli_jtag_dir" ]; then
            if [ "$force" -eq 1 ] || [ ! -x "$cli_jtag_bin/cli_jtag" ]; then
                if [ -n "$cxx_bin" ]; then
                    echo "      Building Raw JTAG / DAP & Boundary Scan CLI in ./cli_jtag ..."
                    if (cd "$cli_jtag_dir" && make clean >/dev/null 2>&1 && make CXX="$cxx_bin"); then
                        echo "      Built: $cli_jtag_bin/cli_jtag"
                    else
                        echo "[WARN] cli_jtag build failed (you can retry via: cd cli_jtag && ./compile.sh)"
                    fi
                fi
            else
                echo "      Raw JTAG / BSR CLI already built    : $cli_jtag_bin/cli_jtag"
            fi
        fi
    fi

    # 4. Activate local PATH & SDK variables in the caller's shell
    export OMNI_SDK_ROOT="$root"
    if [ -d "$tc_bin" ]; then
        _omni_prepend_path "$tc_bin"
        export TOOLCHAIN="$tc_bin/arm-none-eabi"
    fi
    if [ -d "$tools_bin" ]; then
        _omni_prepend_path "$tools_bin"
    fi
    if [ -d "$cli_jtag_bin" ]; then
        _omni_prepend_path "$cli_jtag_bin"
    fi

    echo "[3/3] Environment Summary:"
    if command -v arm-none-eabi-gcc >/dev/null 2>&1; then
        echo "      ARM GCC   : $(command -v arm-none-eabi-gcc)"
        echo "      Version   : $(arm-none-eabi-gcc --version | head -n 1)"
    else
        echo "      ARM GCC   : NOT FOUND"
    fi
    if [ -x "$tools_bin/stm32_remote_jtag" ]; then
        echo "      JTAG Tool : $tools_bin/stm32_remote_jtag"
    else
        echo "      JTAG Tool : python3 $tools_dir/stm32_remote_jtag.py"
    fi
    if [ -x "$cli_jtag_bin/cli_jtag" ]; then
        echo "      JTAG BSR  : $cli_jtag_bin/cli_jtag"
    fi
    echo "      OMNI_SDK  : $OMNI_SDK_ROOT"
    echo "========================================================================"

    if [ "$_omni_is_sourced" -eq 0 ]; then
        echo "[NOTE] You ran this script directly instead of sourcing it."
        echo "       Local tools were installed, and project Makefiles auto-detect ./toolchain/."
        echo "       To also add arm-none-eabi-gcc & stm32_remote_jtag to your shell PATH, run:"
        echo "         source $root/setup_tools.sh"
    else
        echo "Ready! Quick test commands:"
        echo "  cd \"$root/freertos_led_relay_buzzer\" && ./compile.sh && ./program.sh <emulator-ip>"
        echo "  cd \"$root/led_relay_buzzer\"          && ./compile.sh && ./program.sh <emulator-ip>"
    fi
    return 0
}

_omni_install_main "$_omni_root" "$_omni_force" "$_omni_check_only"
_omni_finish $?
