# ==============================================================================
# Bare-Metal STM32F429 Example Makefile (for cli_jtag)
# ==============================================================================

# Auto-detect Arm GNU Toolchain: local ./toolchain/, system $PATH, or Xilinx Vitis
LOCAL_ARM_BIN := $(abspath ../../../toolchain/arm-gnu-toolchain/bin)
VITIS_ARM_BIN := /tools/Xilinx/Vitis/2024.1/gnu/aarch32/lin/gcc-arm-none-eabi/bin
TOOLCHAIN     ?= $(shell \
  if [ -x "$(LOCAL_ARM_BIN)/arm-none-eabi-gcc" ]; then echo "$(LOCAL_ARM_BIN)/arm-none-eabi"; \
  elif command -v arm-none-eabi-gcc >/dev/null 2>&1; then echo arm-none-eabi; \
  else echo "$(VITIS_ARM_BIN)/arm-none-eabi"; fi)

CC      = $(TOOLCHAIN)-gcc
OBJCOPY = $(TOOLCHAIN)-objcopy
SIZE    = $(TOOLCHAIN)-size

CFLAGS  = -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -O2 -Wall -g \
          -nostartfiles -Wl,--build-id=none -Tstm32f429.ld
SRC     = startup_stm32f429.c main.c

TARGET_ELF = blink.elf
TARGET_BIN = blink.bin

JTAG_HOST ?=
JTAG_PORT ?= 4545
JTAG_ARGS  = $(if $(JTAG_HOST),-h $(JTAG_HOST)) -p $(JTAG_PORT)

all: $(TARGET_BIN)

$(TARGET_ELF): $(SRC) stm32f429.ld
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET_ELF)
	$(SIZE) $(TARGET_ELF)

$(TARGET_BIN): $(TARGET_ELF)
	$(OBJCOPY) -O binary $(TARGET_ELF) $(TARGET_BIN)
	@echo "Built successfully: $(TARGET_BIN)"

# Flash to target using cli_jtag (override host with: make flash JTAG_HOST=192.168.0.213)
flash: $(TARGET_BIN)
	../../bin/cli_jtag $(JTAG_ARGS) -f $(TARGET_BIN)

clean:
	rm -f $(TARGET_ELF) $(TARGET_BIN) *.o

.PHONY: all clean flash
