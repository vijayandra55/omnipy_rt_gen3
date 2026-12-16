# ============================================================================
# OmniPy STM32 JTAG / SWD End-User Programmer (CLI + Qt GUI)
# ============================================================================

.PHONY: all cli gui clean

all: cli gui

cli:
	$(MAKE) -C cli all

gui:
	$(MAKE) -C gui all

clean:
	$(MAKE) -C cli clean
	$(MAKE) -C gui clean
