#!/usr/bin/env bash
# ==============================================================================
# compile.sh — Build OmniPy STM32F429 Bare-Metal LED/Relay/Buzzer Firmware
# ==============================================================================
# Usage:
#   ./compile.sh                  # incremental build
#   ./compile.sh clean            # clean rebuild
#   ./compile.sh OPT_LEVEL=-O0    # unoptimized build for single-step debugging
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

if [[ "${1:-}" == "clean" ]]; then
    shift
    echo "=== Cleaning and building bare-metal firmware ==="
    make clean
    make "$@"
else
    echo "=== Building bare-metal firmware ==="
    make "$@"
fi

echo "Build outputs ready in: $SCRIPT_DIR/bin/"
ls -lh bin/user_app.elf bin/user_app.bin bin/user_app.hex
