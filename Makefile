# ============================================================================
# OmniPy RT Gen3 (omnipy_rt_gen3) — Top-Level Convenience Makefile
#
# Common targets:
#   make                  Build SDK library, all C PC apps, OpenOCD bridge, and JTAG tools
#   make lib              Build user_transparent_lib (.a and .so)
#   make test             Build and run the loopback UDP/TCP/JLayer unit & integration tests
#   make apps             Build all 17 C user_transparent_app PC applications
#   make openocd-bridge   Build user_transparent_app/jtag/omni_sjtag_openocd/omni_sjtag_bridge
#   make jtag-gui         Build the Qt5/Qt6 JTAG/SWD Mass Programmer GUI
#   make flir-gui         Build the Qt5/Qt6 FLIR Lepton Live Thermal Camera GUI (SPI3 + I2C1)
#   make serial-gui       Build the Qt5/Qt6 STM32F4 Serial / RS485 HyperTerminal GUI
#   make tools            Build virtual_board C++17 host tools (stm32_remote_jtag & cli_jtag)
#   make clean            Remove all host build artifacts
# ============================================================================

.PHONY: all lib test apps openocd-bridge jtag-gui flir-gui serial-gui tools clean

all: lib apps openocd-bridge tools

lib:
	$(MAKE) -C user_transparent_lib all

test:
	$(MAKE) -C user_transparent_lib test

apps: lib
	$(MAKE) -C user_transparent_app all

openocd-bridge: lib
	$(MAKE) -C user_transparent_app/jtag/omni_sjtag_openocd all

jtag-gui: lib
	$(MAKE) -C user_transparent_app/jtag/omni_jtag_programmer_gui all

flir-gui: lib
	$(MAKE) -C user_transparent_app/flir_lepton/gui all

serial-gui: lib
	$(MAKE) -C user_transparent_app/serial_terminal_gui all

tools:
	$(MAKE) -C virtual_board/tools all
	$(MAKE) -C virtual_board/cli_jtag all

clean:
	$(MAKE) -C user_transparent_lib clean
	$(MAKE) -C user_transparent_app clean
	$(MAKE) -C user_transparent_app/jtag/omni_sjtag_openocd clean
	$(MAKE) -C user_transparent_app/jtag/omni_jtag_programmer_gui clean
	$(MAKE) -C user_transparent_app/flir_lepton/gui clean
	$(MAKE) -C user_transparent_app/serial_terminal_gui clean
	$(MAKE) -C virtual_board/tools clean
	$(MAKE) -C virtual_board/cli_jtag clean
