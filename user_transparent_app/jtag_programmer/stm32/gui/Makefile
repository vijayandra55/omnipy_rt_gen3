# ============================================================================
# OmniPy STM32 JTAG / SWD End-User Programmer (Qt6 / Qt5 GUI)
# Self-Contained Open-Source Makefile (zero external repository dependencies)
# ============================================================================

QMAKE    ?= $(shell command -v qmake6 2>/dev/null || command -v qmake 2>/dev/null)
BUILD_MK := build/Makefile.qt

# Cross-platform Windows / Linux target detection (native or cross-qmake / TARGET_OS=win32|linux)
ifeq ($(TARGET_OS),win32)
  IS_WINDOWS := 1
else ifeq ($(TARGET_OS),linux)
  IS_WINDOWS := 0
else
  QMAKE_SPEC := $(if $(QMAKE),$(shell $(QMAKE) -query QMAKE_XSPEC 2>/dev/null),)
  ifneq (,$(findstring win32,$(QMAKE_SPEC))$(findstring mingw,$(QMAKE_SPEC)))
    IS_WINDOWS := 1
  else ifeq ($(OS),Windows_NT)
    IS_WINDOWS := 1
  endif
endif

ifeq ($(IS_WINDOWS),1)
  EXE_EXT := .exe
else
  EXE_EXT :=
endif
TARGET := bin/stm32_programmer_gui$(EXE_EXT)

LIB_SOURCES := \
    lib/omni_stm32_sdk.h \
    lib/stm32_prog_engine.h lib/stm32_prog_engine.c \
    lib/transport/zproto_defs.h lib/transport/ztransport.h lib/transport/ztransport.c \
    lib/gpio/wiegand_gpio.h lib/gpio/wiegand_gpio.c \
    lib/jtag/swd.h lib/jtag/swd.c \
    lib/jtag/jlayer.h lib/jtag/jlayer.c \
    lib/jtag/jtag_prog.h lib/jtag/jtag_prog.c \
    lib/jtag/sjtag.h lib/jtag/sjtag.c

.PHONY: all clean run

all: $(TARGET)

$(BUILD_MK): stm32_programmer_gui.pro
	@if [ -z "$(QMAKE)" ]; then \
		echo "ERROR: Neither qmake6 nor qmake found. Install qt6-base-dev or qtbase5-dev."; \
		exit 1; \
	fi
	@mkdir -p build bin
	cd build && $(QMAKE) ../stm32_programmer_gui.pro -o Makefile.qt

$(TARGET): $(BUILD_MK) $(LIB_SOURCES) \
    programmer_worker.hpp programmer_worker.cpp \
    mainwindow.hpp mainwindow.cpp main.cpp
	$(MAKE) -C build -f Makefile.qt

run: all
	./$(TARGET)

clean:
	@if [ -f $(BUILD_MK) ]; then $(MAKE) -C build -f Makefile.qt distclean >/dev/null 2>&1 || true; fi
	rm -rf build bin
