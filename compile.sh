#!/usr/bin/env bash
# ==============================================================================
# OmniPy RT Gen3 (omnipy_rt_gen3) — Full Repository Build Script (Linux / macOS)
# ==============================================================================
# Compiles every buildable component in the repository:
#   1. Host C11 SDK (user_transparent_lib) & loopback test suite
#   2. All 17 Host C CLI applications (user_transparent_app)
#   3. OpenOCD / GDB SWD & JTAG bridge (omni_sjtag_bridge)
#   4. Standalone STM32 JTAG / SWD CLI programmer (jtag_programmer/stm32/cli)
#   5. All 7 self-contained app C11 libraries (*/lib)
#   6. Virtual Board C++17 host tools (stm32_remote_jtag & cli_jtag)
#   7. All 6 self-contained Qt6 / Qt5 desktop GUI applications
#   8. All 4 STM32F429 bare-metal & FreeRTOS firmware samples (arm-none-eabi-gcc)
#
# Usage:
#   ./compile.sh                # Incremental build of all components
#   ./compile.sh clean          # Clean all artifacts and rebuild everything
#   ./compile.sh --clean-only   # Clean all build artifacts without building
#   ./compile.sh --no-qt        # Skip the 6 Qt6 / Qt5 desktop GUIs
#   ./compile.sh --no-arm       # Skip the 4 STM32F429 ARM firmware samples
#   ./compile.sh --no-test      # Compile tests without executing them
#   ./compile.sh --cmake        # Also build CMake targets (cmake-build-release/)
#   ./compile.sh -j 4           # Set parallel make job count
#   ./compile.sh --keep-going   # Continue remaining targets if one fails
#   ./compile.sh --help         # Show this help message
# ==============================================================================
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DO_CLEAN=0
CLEAN_ONLY=0
BUILD_QT=1
BUILD_ARM=1
RUN_TESTS=1
BUILD_CMAKE=0
KEEP_GOING=0
JOBS=""

usage() {
    cat <<'EOF'
OmniPy RT Gen3 (omnipy_rt_gen3) — Build All Components

Usage:
  ./compile.sh [OPTIONS]

Options:
  (no options)   Compile every component in the repository (SDK, 17 C apps,
                 OpenOCD bridge, STM32 CLI, 7 standalone libs, C++17 JTAG tools,
                 6 Qt desktop GUIs, and 4 STM32F429 ARM firmware samples).
  clean, --clean Clean all build artifacts first, then compile everything.
  --clean-only   Remove all build artifacts across the repository and exit.
  --no-qt        Skip the 6 Qt6 / Qt5 desktop GUI applications.
  --no-arm       Skip the 4 STM32F429 bare-metal & FreeRTOS firmware samples.
  --no-test      Compile user_transparent_lib tests without executing them.
  --cmake        Also run CMake builds (into cmake-build-release/) for all
                 CMake-enabled projects.
  -j, --jobs N   Number of parallel build jobs (default: auto-detected CPUs).
  --keep-going   Continue compiling remaining targets even if one fails.
  -h, --help     Show this help message.

Prerequisites:
  See BUILDING.md or run: ./tools/install_tools.sh --check
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        clean|--clean) DO_CLEAN=1; shift ;;
        --clean-only)  DO_CLEAN=1; CLEAN_ONLY=1; shift ;;
        --no-qt)       BUILD_QT=0; shift ;;
        --no-arm)      BUILD_ARM=0; shift ;;
        --no-test)     RUN_TESTS=0; shift ;;
        --cmake)       BUILD_CMAKE=1; shift ;;
        --keep-going)  KEEP_GOING=1; shift ;;
        -j|--jobs)
            if [[ $# -lt 2 ]] || [[ ! "$2" =~ ^[0-9]+$ ]] || [[ "$2" -lt 1 ]]; then
                echo "ERROR: $1 requires a positive integer argument." >&2
                exit 2
            fi
            JOBS="$2"
            shift 2
            ;;
        -j[0-9]*)
            JOBS="${1#-j}"
            shift
            ;;
        -h|--help)     usage; exit 0 ;;
        *)
            echo "ERROR: Unknown option: $1" >&2
            echo "Run './compile.sh --help' for usage." >&2
            exit 2
            ;;
    esac
done

detect_jobs() {
    if command -v nproc >/dev/null 2>&1; then
        nproc
    elif command -v sysctl >/dev/null 2>&1; then
        sysctl -n hw.ncpu 2>/dev/null || echo 4
    else
        echo 4
    fi
}

if [[ -z "${JOBS}" ]]; then
    JOBS="$(detect_jobs)"
fi

# Detect Windows MSYS2 / MinGW environment
IS_MSYS=0
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) IS_MSYS=1 ;;
esac

# Auto-include local Arm GNU Toolchain installed by virtual_board/setup_tools.sh
LOCAL_ARM_BIN="${REPO_ROOT}/virtual_board/toolchain/arm-gnu-toolchain/bin"
if [[ -d "${LOCAL_ARM_BIN}" ]]; then
    export PATH="${LOCAL_ARM_BIN}:${PATH}"
fi

# Target registries
STANDALONE_LIBS=(
    "user_transparent_app/jtag/omni_jtag_programmer_gui/lib"
    "user_transparent_app/jtag_programmer/stm32/cli/lib"
    "user_transparent_app/jtag_programmer/stm32/gui/lib"
    "user_transparent_app/flir_lepton/gui/lib"
    "user_transparent_app/serial_terminal_gui/lib"
    "user_transparent_app/signal_generator_gui/lib"
    "user_transparent_app/board_demo_gui/lib"
)

QT_GUI_DIRS=(
    "user_transparent_app/jtag/omni_jtag_programmer_gui"
    "user_transparent_app/jtag_programmer/stm32/gui"
    "user_transparent_app/flir_lepton/gui"
    "user_transparent_app/serial_terminal_gui"
    "user_transparent_app/signal_generator_gui"
    "user_transparent_app/board_demo_gui"
)

STM32_FW_DIRS=(
    "virtual_board/led_blink"
    "virtual_board/led_relay_buzzer"
    "virtual_board/freertos_led_relay_buzzer"
    "virtual_board/cli_jtag/example/led_blink"
)

CMAKE_HOST_DIRS=(
    "user_transparent_lib"
    "user_transparent_app/jtag_programmer/stm32/cli"
)

# Result tracking
RESULTS=()
PASS_COUNT=0
FAIL_COUNT=0
SKIP_COUNT=0

record_result() {
    local status="$1"
    local label="$2"
    local detail="${3:-}"
    RESULTS+=("${status}|${label}|${detail}")
    case "${status}" in
        PASS) PASS_COUNT=$((PASS_COUNT + 1)) ;;
        FAIL) FAIL_COUNT=$((FAIL_COUNT + 1)) ;;
        SKIP) SKIP_COUNT=$((SKIP_COUNT + 1)) ;;
    esac
}

run_step() {
    local label="$1"
    shift
    echo ""
    echo "------------------------------------------------------------------------"
    echo ">>> ${label}"
    echo "------------------------------------------------------------------------"
    if "$@"; then
        record_result "PASS" "${label}"
        return 0
    else
        local rc=$?
        record_result "FAIL" "${label}" "exit ${rc}"
        echo "[ERROR] Failed: ${label} (exit ${rc})" >&2
        if [[ "${KEEP_GOING}" -eq 0 ]]; then
            print_summary
            exit "${rc}"
        fi
        return 0
    fi
}

clean_all() {
    echo ""
    echo "========================================================================"
    echo "  Cleaning all build artifacts..."
    echo "========================================================================"

    make -C "${REPO_ROOT}" clean

    local d
    for d in "${STANDALONE_LIBS[@]}"; do
        make -C "${REPO_ROOT}/${d}" RM="rm -rf" clean
    done

    for d in "${STM32_FW_DIRS[@]}"; do
        make -C "${REPO_ROOT}/${d}" clean
    done

    for d in "${CMAKE_HOST_DIRS[@]}" "${QT_GUI_DIRS[@]}"; do
        rm -rf "${REPO_ROOT}/${d}/cmake-build-release"
    done

    echo "Clean complete."
}

build_cmake_dir() {
    local rel_dir="$1"
    local src_dir="${REPO_ROOT}/${rel_dir}"
    local bld_dir="${src_dir}/cmake-build-release"
    local gen_args=()

    if [[ "${IS_MSYS}" -eq 1 ]]; then
        if command -v ninja >/dev/null 2>&1; then
            gen_args=(-G Ninja)
        else
            gen_args=(-G "MinGW Makefiles")
        fi
    fi

    cmake -S "${src_dir}" -B "${bld_dir}" "${gen_args[@]}" -DCMAKE_BUILD_TYPE=Release
    cmake --build "${bld_dir}" --parallel "${JOBS}"
}

build_qt_gui_dir() {
    local rel_dir="$1"
    local full_dir="${REPO_ROOT}/${rel_dir}"

    if command -v qmake6 >/dev/null 2>&1 || command -v qmake >/dev/null 2>&1; then
        if make -j"${JOBS}" -C "${full_dir}" all; then
            return 0
        fi
        # On Windows MSYS2, if qmake's win32-g++ Makefile conflicts with MSYS make,
        # automatically retry with CMake + Ninja / MinGW Makefiles.
        if [[ "${IS_MSYS}" -eq 1 ]] && command -v cmake >/dev/null 2>&1; then
            echo "[INFO] Retrying ${rel_dir} via CMake..."
            rm -rf "${full_dir}/build"
            build_cmake_dir "${rel_dir}"
            return $?
        fi
        return 1
    elif command -v cmake >/dev/null 2>&1; then
        echo "[INFO] qmake not found; building ${rel_dir} via CMake..."
        build_cmake_dir "${rel_dir}"
        return $?
    else
        echo "ERROR: Neither qmake6/qmake nor cmake found for ${rel_dir}." >&2
        echo "       Install Qt6/Qt5 (see BUILDING.md or run ./tools/install_tools.sh) or pass --no-qt." >&2
        return 1
    fi
}

print_summary() {
    local elapsed=$(( $(date +%s) - START_TIME ))
    echo ""
    echo "========================================================================"
    echo "  OmniPy RT Gen3 — Build Summary (${elapsed}s)"
    echo "========================================================================"
    local entry status label detail
    for entry in "${RESULTS[@]}"; do
        IFS='|' read -r status label detail <<< "${entry}"
        if [[ -n "${detail}" ]]; then
            printf "  [%-4s] %s (%s)\n" "${status}" "${label}" "${detail}"
        else
            printf "  [%-4s] %s\n" "${status}" "${label}"
        fi
    done
    echo "------------------------------------------------------------------------"
    echo "  Passed: ${PASS_COUNT}   Skipped: ${SKIP_COUNT}   Failed: ${FAIL_COUNT}"
    echo "========================================================================"
}

START_TIME="$(date +%s)"

echo "========================================================================"
echo "  OmniPy RT Gen3 (omnipy_rt_gen3) — Compile All"
echo "  Repository : ${REPO_ROOT}"
echo "  Platform   : $(uname -s) $(uname -m)"
echo "  Jobs       : -j${JOBS}"
echo "========================================================================"

if [[ "${DO_CLEAN}" -eq 1 ]]; then
    clean_all
    if [[ "${CLEAN_ONLY}" -eq 1 ]]; then
        exit 0
    fi
fi

# Verify core host build tools before starting
missing_core=0
for tool in gcc g++ make; do
    if ! command -v "${tool}" >/dev/null 2>&1; then
        echo "[ERROR] Required build tool '${tool}' not found in PATH." >&2
        missing_core=1
    fi
done
if [[ "${missing_core}" -ne 0 ]]; then
    echo "        Install required tools via ./tools/install_tools.sh or see BUILDING.md." >&2
    exit 1
fi

# 1. Host C11 SDK (user_transparent_lib) & loopback test binary
run_step "Host C11 SDK (user_transparent_lib)" \
    make -j"${JOBS}" -C "${REPO_ROOT}/user_transparent_lib" all

if [[ "${RUN_TESTS}" -eq 1 ]]; then
    run_step "Host C11 SDK Loopback Tests (user_transparent_lib)" \
        make -C "${REPO_ROOT}/user_transparent_lib" test
else
    if [[ "${IS_MSYS}" -eq 1 ]]; then
        run_step "Host C11 SDK Test Binary (compile only)" \
            make -j"${JOBS}" -C "${REPO_ROOT}/user_transparent_lib" lib/test/run_tests.exe
    else
        run_step "Host C11 SDK Test Binary (compile only)" \
            make -j"${JOBS}" -C "${REPO_ROOT}/user_transparent_lib" lib/test/run_tests
    fi
fi

# 2. All 17 Host C CLI Applications (user_transparent_app)
run_step "17 Host C CLI Applications (user_transparent_app)" \
    make -j"${JOBS}" -C "${REPO_ROOT}/user_transparent_app" all

# 3. OpenOCD / GDB SWD & JTAG Bridge
run_step "OpenOCD / GDB SWD & JTAG Bridge (omni_sjtag_openocd)" \
    make -j"${JOBS}" -C "${REPO_ROOT}/user_transparent_app/jtag/omni_sjtag_openocd" all

# 4. Standalone STM32 JTAG / SWD Programmer CLI
run_step "Standalone STM32 Programmer CLI (jtag_programmer/stm32/cli)" \
    make -j"${JOBS}" -C "${REPO_ROOT}/user_transparent_app/jtag_programmer/stm32/cli" all

# 5. All 7 Self-Contained Bundled C11 Libraries (*/lib)
for d in "${STANDALONE_LIBS[@]}"; do
    run_step "Standalone C11 Library (${d})" \
        make -j"${JOBS}" -C "${REPO_ROOT}/${d}" all
done

# 6. Virtual Board C++17 Host Tools (stm32_remote_jtag & cli_jtag)
run_step "Virtual Board C++17 Remote JTAG CLI (virtual_board/tools)" \
    make -j"${JOBS}" -C "${REPO_ROOT}/virtual_board/tools" all

run_step "Virtual Board C++17 Raw JTAG / BSR CLI (virtual_board/cli_jtag)" \
    make -j"${JOBS}" -C "${REPO_ROOT}/virtual_board/cli_jtag" all

# 7. All 6 Self-Contained Qt6 / Qt5 Desktop GUI Applications
if [[ "${BUILD_QT}" -eq 1 ]]; then
    for d in "${QT_GUI_DIRS[@]}"; do
        run_step "Qt Desktop GUI (${d})" build_qt_gui_dir "${d}"
    done
else
    record_result "SKIP" "6 Qt Desktop GUIs" "--no-qt"
fi

# 8. All 4 STM32F429 Bare-Metal & FreeRTOS Firmware Samples
if [[ "${BUILD_ARM}" -eq 1 ]]; then
    if ! command -v arm-none-eabi-gcc >/dev/null 2>&1; then
        echo ""
        echo "[ERROR] arm-none-eabi-gcc not found in PATH or virtual_board/toolchain/." >&2
        echo "        Install via ./tools/install_tools.sh, 'source virtual_board/setup_tools.sh'," >&2
        echo "        or pass --no-arm to skip STM32F429 firmware samples." >&2
        record_result "FAIL" "4 STM32F429 Firmware Samples" "arm-none-eabi-gcc missing"
        if [[ "${KEEP_GOING}" -eq 0 ]]; then
            print_summary
            exit 1
        fi
    else
        for d in "${STM32_FW_DIRS[@]}"; do
            run_step "STM32F429 Firmware (${d})" \
                make -j"${JOBS}" -C "${REPO_ROOT}/${d}" all
        done
    fi
else
    record_result "SKIP" "4 STM32F429 Firmware Samples" "--no-arm"
fi

# Optional: CMake builds for all CMake-enabled projects (--cmake)
if [[ "${BUILD_CMAKE}" -eq 1 ]]; then
    if ! command -v cmake >/dev/null 2>&1; then
        echo "[ERROR] --cmake requested, but 'cmake' was not found in PATH." >&2
        record_result "FAIL" "CMake Builds" "cmake missing"
        if [[ "${KEEP_GOING}" -eq 0 ]]; then
            print_summary
            exit 1
        fi
    else
        for d in "${CMAKE_HOST_DIRS[@]}"; do
            run_step "CMake Build (${d})" build_cmake_dir "${d}"
        done
        if [[ "${BUILD_QT}" -eq 1 ]]; then
            for d in "${QT_GUI_DIRS[@]}"; do
                run_step "CMake Build (${d})" build_cmake_dir "${d}"
            done
        fi
    fi
fi

print_summary

if [[ "${FAIL_COUNT}" -ne 0 ]]; then
    exit 1
fi
exit 0
