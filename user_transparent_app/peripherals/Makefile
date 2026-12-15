# ============================================================================
# OmniPy Peripheral User Applications — Convenience Makefile
#
# Builds all 9 standalone peripheral PC apps (ADC, DAC, LED, GPIO, I2C, SPI,
# UART, RS485, RS232). Each app defines OMNI_BOARD_IP at line 1 of its .c
# file and also supports `make clean all BOARD_IP=<ip>`.
# ============================================================================

LIB_ROOT := ../../user_transparent_lib

APP_DIRS := \
	adc \
	dac \
	led \
	gpio \
	i2c \
	spi \
	uart \
	rs485 \
	rs232

.PHONY: all lib clean $(APP_DIRS)

all: lib $(APP_DIRS)

lib:
	$(MAKE) -C $(LIB_ROOT) static

$(APP_DIRS): lib
	$(MAKE) -C $@ all

clean:
	@for d in $(APP_DIRS); do $(MAKE) -C $$d clean; done
