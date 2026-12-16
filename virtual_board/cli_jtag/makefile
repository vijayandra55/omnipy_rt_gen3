# ==============================================================================
# OmniPy STM32F4 JTAG / DAP & Boundary Scan CLI Makefile (`cli_jtag`)
# ==============================================================================
# Targets:
#   make              Build bin/cli_jtag
#   make clean        Remove build outputs (bin/)
#   make install      Optional: install cli_jtag into $(PREFIX)/bin
# ==============================================================================

CXX      ?= g++
PREFIX   ?= /usr/local

# Cross-platform target OS detection (native Windows/Linux, MinGW cross-compile, or TARGET_OS=win32|linux)
ifeq ($(TARGET_OS),win32)
  IS_WINDOWS := 1
else ifeq ($(TARGET_OS),linux)
  IS_WINDOWS := 0
else
  TARGET_MACHINE := $(shell $(CXX) -dumpmachine 2>/dev/null)
  ifeq ($(strip $(TARGET_MACHINE)),)
    ifeq ($(OS),Windows_NT)
      IS_WINDOWS := 1
    endif
  else ifneq (,$(findstring mingw,$(TARGET_MACHINE))$(findstring msys,$(TARGET_MACHINE))$(findstring cygwin,$(TARGET_MACHINE))$(findstring windows,$(TARGET_MACHINE)))
    IS_WINDOWS := 1
  endif
endif

ifeq ($(IS_WINDOWS),1)
  EXE_EXT := .exe
else
  EXE_EXT :=
endif

OUTDIR   := bin
OUTPUT   := cli_jtag
TARGET   := $(OUTDIR)/$(OUTPUT)$(EXE_EXT)

include config.opt
include config.inc
include config.src

ALLCPPBASE := $(notdir $(basename $(CPP_SRC)))
ALLOBJ     := $(addprefix $(OUTDIR)/, $(addsuffix .o, $(ALLCPPBASE)))

HDRS := cli_menu.hpp jtag_client.hpp ini_file.h lqfp100_pinout.hpp

all: $(TARGET)
	@echo ""
	@echo "Built Raw JTAG / DAP & Boundary Scan CLI:"
	@ls -lh $(TARGET)

$(OUTDIR):
	@mkdir -p $(OUTDIR)

$(TARGET): $(ALLOBJ) | $(OUTDIR)
	@echo "Linking $@ ..."
	$(CXX) $(CF1) $(CF2) $(ALLOBJ) -o $@ $(CONFIG_LIB)

define COMPILE_CPP_TEMPLATE
$(OUTDIR)/$(notdir $(basename $(1))).o: $(1) $(HDRS) | $(OUTDIR)
	@echo "Compiling $$< ..."
	$(CXX) -c $(CF1) $(CF2) $(INCLUDE_DIR) "$$<" -o "$$@"
endef
$(foreach src, $(CPP_SRC), $(eval $(call COMPILE_CPP_TEMPLATE, $(src))))

install: $(TARGET)
	install -d "$(DESTDIR)$(PREFIX)/bin"
	install -m 0755 "$(TARGET)" "$(DESTDIR)$(PREFIX)/bin/$(OUTPUT)"

clean:
	rm -rf $(OUTDIR)

.PHONY: all clean install
