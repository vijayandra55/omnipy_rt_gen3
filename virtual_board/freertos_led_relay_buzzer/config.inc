# ==============================================================================
# config.inc — Toolchain, Include Paths & Compiler/Linker Flags (FreeRTOS SDK)
# ==============================================================================

# Auto-detect arm-none-eabi toolchain in priority order:
#   1. Local open-source toolchain installed by `source ../setup_tools.sh`
#   2. System PATH (`arm-none-eabi-gcc`)
#   3. Optional Xilinx Vitis fallback
# Override anytime with: make TOOLCHAIN=/path/to/arm-none-eabi
LOCAL_ARM_BIN := $(abspath ../toolchain/arm-gnu-toolchain/bin)
VITIS_ARM_BIN := /tools/Xilinx/Vitis/2024.1/gnu/aarch32/lin/gcc-arm-none-eabi/bin
TOOLCHAIN     ?= $(shell \
  if [ -x "$(LOCAL_ARM_BIN)/arm-none-eabi-gcc" ]; then echo "$(LOCAL_ARM_BIN)/arm-none-eabi"; \
  elif command -v arm-none-eabi-gcc >/dev/null 2>&1; then echo arm-none-eabi; \
  else echo "$(VITIS_ARM_BIN)/arm-none-eabi"; fi)

# Optimization level (-O0 or -O1 recommended for clean single-step debugging)
OPT_LEVEL ?= -O1

# Header search directories (add your own folders with INCL_DIR += ...)
INCL_DIR += .
INCL_DIR += bsp
INCL_DIR += src
INCL_DIR += freertos/include
INCL_DIR += freertos/portable/GCC/ARM_CM3

INCLUDE_DIR = $(INCL_DIR:%=-I%)

# Target MCU flags (STM32F429ZIT6 — ARM Cortex-M4, Thumb-2 soft-float)
MCU_FLAGS = -mcpu=cortex-m4 -mthumb

CFLAGS  = $(MCU_FLAGS) $(OPT_LEVEL) -g3 -std=gnu11 -DSTM32F429xx \
          -ffreestanding -fno-builtin -ffunction-sections -fdata-sections \
          -Wall -Wextra -Wno-unused-parameter

ASFLAGS = $(MCU_FLAGS) -g3

LDFLAGS = $(MCU_FLAGS) -nostdlib -Wl,--gc-sections -Wl,--build-id=none
