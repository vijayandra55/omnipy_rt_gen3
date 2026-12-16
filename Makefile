# ============================================================================
# OmniPy RT Gen3 (omnipy_rt_gen3) — Top-Level Convenience Makefile
#
# Common targets:
#   make                  Build SDK library, all C PC apps, OpenOCD bridge, and JTAG tools
#   make lib              Build user_transparent_lib (.a and .so)
#   make test             Build and run the loopback UDP/TCP/JLayer unit & integration tests
#   make apps             Build all 17 C user_transparent_app PC applications
#   make openocd-bridge   Build user_transparent_app/jtag/omni_sjtag_openocd/omni_sjtag_bridge
#   make jtag-gui         Build the self-contained Qt5/Qt6 JTAG/SWD Mass Programmer GUI
#   make stm32-prog       Build the self-contained STM32 JTAG/SWD Programmer (CLI + GUI)
#   make flir-gui         Build the self-contained Qt5/Qt6 FLIR Lepton Thermal Camera GUI
#   make serial-gui       Build the self-contained Qt5/Qt6 STM32F4 Serial / RS485 Terminal GUI
#   make siggen-gui       Build the self-contained Qt5/Qt6 Dual-Channel Signal Generator GUI
#   make board-demo-gui   Build the self-contained Qt5/Qt6 Board Dance GUI (LEDs, Relay K1 & Buzzer)
#   make tools            Build virtual_board C++17 host tools (stm32_remote_jtag & cli_jtag)
#   make clean            Remove all host build artifacts
# ============================================================================

.PHONY: all lib test apps openocd-bridge jtag-gui stm32-prog flir-gui serial-gui siggen-gui board-demo-gui tools clean

all: lib apps openocd-bridge tools

lib:
	$(MAKE) -C user_transparent_lib all

test:
	$(MAKE) -C user_transparent_lib test

apps: lib
	$(MAKE) -C user_transparent_app all

openocd-bridge: lib
	$(MAKE) -C user_transparent_app/jtag/omni_sjtag_openocd all

jtag-gui:
	$(MAKE) -C user_transparent_app/jtag/omni_jtag_programmer_gui all

stm32-prog:
	$(MAKE) -C user_transparent_app/jtag_programmer/stm32 all

flir-gui:
	$(MAKE) -C user_transparent_app/flir_lepton/gui all

serial-gui:
	$(MAKE) -C user_transparent_app/serial_terminal_gui all

siggen-gui:
	$(MAKE) -C user_transparent_app/signal_generator_gui all

board-demo-gui:
	$(MAKE) -C user_transparent_app/board_demo_gui all

tools:
	$(MAKE) -C virtual_board/tools all
	$(MAKE) -C virtual_board/cli_jtag all

clean:
	$(MAKE) -C user_transparent_lib clean
	$(MAKE) -C user_transparent_app clean
	$(MAKE) -C user_transparent_app/jtag/omni_sjtag_openocd clean
	$(MAKE) -C user_transparent_app/jtag/omni_jtag_programmer_gui clean
	$(MAKE) -C user_transparent_app/jtag_programmer/stm32 clean
	$(MAKE) -C user_transparent_app/flir_lepton/gui clean
	$(MAKE) -C user_transparent_app/serial_terminal_gui clean
	$(MAKE) -C user_transparent_app/signal_generator_gui clean
	$(MAKE) -C user_transparent_app/board_demo_gui clean
	$(MAKE) -C virtual_board/tools clean
	$(MAKE) -C virtual_board/cli_jtag clean
