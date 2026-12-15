#!/usr/bin/env bash
# ==============================================================================
# compile.sh — Build Native C++ JTAG / DAP & Boundary Scan CLI (`cli_jtag`)
# ==============================================================================
# Usage:
#   ./compile.sh          # build bin/cli_jtag
#   ./compile.sh clean    # clean rebuild
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

if [[ "${1:-}" == "clean" ]]; then
    shift
    echo "=== Cleaning and building cli_jtag ==="
    make clean
    make "$@"
else
    echo "=== Building cli_jtag ==="
    make "$@"
fi

echo ""
echo "Ready! Run: $SCRIPT_DIR/bin/cli_jtag --help"
