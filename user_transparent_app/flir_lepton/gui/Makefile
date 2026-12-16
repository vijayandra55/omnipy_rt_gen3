# ============================================================================
# OmniPy RT Gen3 — Open-Source FLIR Lepton Live Thermal Camera GUI (Qt6 / Qt5)
# Uses user_transparent_lib STM32 I2C1 (CCI) + STM32 SPI3 (VoSPI) libraries.
# ============================================================================

LIB_ROOT := ../../../user_transparent_lib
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
TARGET   := bin/flir_thermal_gui$(EXE_EXT)

.PHONY: all lib clean run

all: lib $(TARGET)

lib:
	$(MAKE) -C $(LIB_ROOT) static

$(BUILD_MK): flir_thermal_gui.pro
	@if [ -z "$(QMAKE)" ]; then \
		echo "ERROR: Neither qmake6 nor qmake found. Install qt6-base-dev (or qtbase5-dev) via tools/install_tools.sh or tools/install_tools.bat."; \
		exit 1; \
	fi
	@mkdir -p build bin
	cd build && $(QMAKE) ../flir_thermal_gui.pro -o Makefile.qt

$(TARGET): $(BUILD_MK) \
    flir_spi_i2c_driver.h flir_spi_i2c_driver.c \
    thermal_worker.hpp thermal_worker.cpp \
    thermal_canvas.hpp thermal_canvas.cpp \
    mainwindow.hpp mainwindow.cpp \
    main.cpp \
    ../../common/thermal_utils.h ../../common/thermal_utils.c \
    $(LIB_ROOT)/lib/libomni_transparent.a
	$(MAKE) -C build -f Makefile.qt

run: all
	./$(TARGET)

clean:
	@if [ -f $(BUILD_MK) ]; then $(MAKE) -C build -f Makefile.qt distclean >/dev/null 2>&1 || true; fi
	rm -rf build bin
