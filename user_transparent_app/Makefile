# ============================================================================
# OmniPy User Transparent Applications — Top-Level Convenience Makefile
#
# Every application folder follows the clean cli style:
#   config.opt  -> user compile-time defaults (BOARD_IP, BOARD_PORT, etc.)
#   config.inc  -> include paths (INCL_DIR) & libraries (CONFIG_LIB)
#   config.src  -> source files (SRC / CPP_SRC)
#   Makefile    -> builds bin/<app_name>
# ============================================================================

LIB_ROOT := ../user_transparent_lib

APP_DIRS := \
	flir_lepton \
	flir_lepton/simple_sample \
	mlx90640 \
	mlx90640/simple_sample \
	jtag/stm32f4_arm \
	jtag/nrf52_arm \
	jtag/riscv_jtag \
	jtag/generic_jtag_scan \
	peripherals/adc \
	peripherals/dac \
	peripherals/led \
	peripherals/gpio \
	peripherals/i2c \
	peripherals/spi \
	peripherals/uart \
	peripherals/rs485 \
	peripherals/rs232

.PHONY: all lib clean jtag-gui stm32-prog flir-gui serial-gui siggen-gui board-demo-gui udp-listener-gui $(APP_DIRS)

all: lib $(APP_DIRS)

jtag-gui:
	$(MAKE) -C jtag/omni_jtag_programmer_gui all

stm32-prog:
	$(MAKE) -C jtag_programmer/stm32 all

flir-gui:
	$(MAKE) -C flir_lepton/gui all

serial-gui:
	$(MAKE) -C serial_terminal_gui all

siggen-gui:
	$(MAKE) -C signal_generator_gui all

board-demo-gui:
	$(MAKE) -C board_demo_gui all

udp-listener-gui:
	$(MAKE) -C udp_broadcast_listener_gui all

lib:
	$(MAKE) -C $(LIB_ROOT) static

$(APP_DIRS): lib
	$(MAKE) -C $@ all

clean:
	@for d in $(APP_DIRS); do $(MAKE) -C $$d clean; done
