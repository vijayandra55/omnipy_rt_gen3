#!/usr/bin/env bash
# ==============================================================================
# run_debug.sh — Program, Halt at Reset & Launch Interactive JTAG Debugger
# ==============================================================================
# Usage:
#   ./run_debug.sh                      # uses IP & Port from emulator.ini
#   ./run_debug.sh 192.168.0.213        # override target IP (e.g. Android phone)
#   ./run_debug.sh 192.168.0.213 15554  # override target IP and Port
#
# Inside debugger prompt (`jtag>`):
#   run / halt / step [n] / regs / bp <addr> / x <addr> [len] / uart send r|b|p|f|s
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

MAKE_ARGS=()
if [[ -n "${1:-}" ]]; then
    MAKE_ARGS+=("JTAG_HOST=$1")
fi
if [[ -n "${2:-}" ]]; then
    MAKE_ARGS+=("JTAG_PORT=$2")
fi

echo "=== Building, programming & halting at Reset_Handler ==="
if ! make flash "${MAKE_ARGS[@]}"; then
    echo ""
    echo "[ERROR] Could not connect to Remote JTAG server (:15554)."
    echo "  1. Ensure BOARD SWITCH is in Pos 2 (REMOTE JTAG) on the Android emulator (or ./run_emu.sh on PC)."
    echo "  2. Pass the IP:  ./run_debug.sh <emulator-ip>   (or set IP= in emulator.ini)."
    exit 1
fi

echo ""
echo "=== Launching interactive Remote JTAG debugger ==="
echo "  Quick tips: 'run' to start FreeRTOS, 'halt' + 'regs' to inspect MSP/PSP,"
echo "              'uart send s' for heap/stack status, 'uart send r' to toggle Relay."
echo ""
exec make debug "${MAKE_ARGS[@]}"
