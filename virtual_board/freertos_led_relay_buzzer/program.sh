#!/usr/bin/env bash
# ==============================================================================
# program.sh — Compile & Program FreeRTOS Firmware over Remote JTAG (Port 15554)
# ==============================================================================
# Usage:
#   ./program.sh                        # uses IP & Port from emulator.ini
#   ./program.sh 192.168.0.213          # override target IP (e.g. Android phone)
#   ./program.sh 192.168.0.213 15554    # override target IP and Port
#
# Note: On the Omnipy RT Android app, flip BOARD SWITCH to Pos 2 (REMOTE JTAG).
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

echo "=== Programming FreeRTOS firmware via Remote JTAG (:15554) ==="
if ! make jtag_program "${MAKE_ARGS[@]}"; then
    echo ""
    echo "[ERROR] Remote JTAG programming failed."
    echo "  1. On Android Omnipy RT -> Emu Mode -> Board tab, flip BOARD SWITCH to Pos 2 (REMOTE JTAG)."
    echo "  2. Pass your emulator IP:  ./program.sh <phone-or-pc-ip>   (or edit emulator.ini)."
    exit 1
fi
