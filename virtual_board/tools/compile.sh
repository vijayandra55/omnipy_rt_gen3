#!/usr/bin/env bash
# ==============================================================================
# compile.sh — Build Native C++ Remote JTAG Interface Tool (`stm32_remote_jtag`)
# ==============================================================================
# Usage:
#   ./compile.sh          # build bin/stm32_remote_jtag & bin/libjlayer_client.a
#   ./compile.sh clean    # clean rebuild
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

if [[ "${1:-}" == "clean" ]]; then
    shift
    echo "=== Cleaning and building stm32_remote_jtag interface tool ==="
    make clean
    make "$@"
else
    echo "=== Building stm32_remote_jtag interface tool ==="
    make "$@"
fi

echo ""
echo "Ready! Starter projects (led_blink, led_relay_buzzer, freertos_led_relay_buzzer)"
echo "will automatically detect and use: $SCRIPT_DIR/bin/stm32_remote_jtag"
