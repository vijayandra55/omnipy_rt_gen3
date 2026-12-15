#!/usr/bin/env bash
# ==============================================================================
# run.sh — Program, Run FreeRTOS Firmware & Stream Live Debug6 UART Output
# ==============================================================================
# Usage:
#   ./run.sh                            # uses IP & Port from emulator.ini
#   ./run.sh 192.168.0.213              # override target IP (e.g. Android phone)
#   ./run.sh 192.168.0.213 15554        # override target IP and Port
#   ./run.sh 192.168.0.213 --no-uart    # program & run without following UART
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

FOLLOW_UART=1
HOST=""
PORT=""

for arg in "$@"; do
    case "$arg" in
        --no-uart) FOLLOW_UART=0 ;;
        *)
            if [[ -z "$HOST" ]]; then
                HOST="$arg"
            elif [[ -z "$PORT" ]]; then
                PORT="$arg"
            fi
            ;;
    esac
done

MAKE_ARGS=()
[[ -n "$HOST" ]] && MAKE_ARGS+=("JTAG_HOST=$HOST")
[[ -n "$PORT" ]] && MAKE_ARGS+=("JTAG_PORT=$PORT")

echo "=== Building, programming & starting FreeRTOS firmware ==="
if ! make jtag_program "${MAKE_ARGS[@]}"; then
    echo ""
    echo "[ERROR] Could not connect to Remote JTAG server (:15554)."
    echo "  1. Ensure BOARD SWITCH is in Pos 2 (REMOTE JTAG) on the Android emulator (or ./run_emu.sh on PC)."
    echo "  2. Pass the IP:  ./run.sh <emulator-ip>   (or set IP= in emulator.ini)."
    exit 1
fi

if [[ "$FOLLOW_UART" -eq 1 ]]; then
    echo ""
    echo "=== Streaming live FreeRTOS Debug6 UART (press Ctrl+C to detach; firmware keeps running) ==="
    make uart "${MAKE_ARGS[@]}"
fi
