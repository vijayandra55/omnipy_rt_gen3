# ==============================================================================
# OmniPy STM32F429 Remote JTAG Interface Tool Makefile (End-User SDK)
# ==============================================================================
# Builds the native C++17 Remote JTAG programmer, debugger & Debug6 UART CLI
# (`bin/stm32_remote_jtag`) and static client library (`bin/libjlayer_client.a`).
#
# Targets:
#   make              Build bin/stm32_remote_jtag and bin/libjlayer_client.a
#   make clean        Remove build outputs (bin/)
#   make install      Optional: install stm32_remote_jtag into $(PREFIX)/bin
# ==============================================================================

CXX      ?= g++
AR       ?= ar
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
  EXE_EXT  := .exe
  CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -DWIN32
  LDFLAGS  ?= -lws2_32
else
  EXE_EXT  :=
  CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pthread -DLINUX
  LDFLAGS  ?= -pthread
endif

SRCDIR     := src
OUTDIR     := bin
CLIENT_BIN := $(OUTDIR)/stm32_remote_jtag$(EXE_EXT)
CLIENT_LIB := $(OUTDIR)/libjlayer_client.a

HDRS := $(SRCDIR)/jlayer_protocol.hpp \
        $(SRCDIR)/jlayer_client.hpp \
        $(SRCDIR)/emulator_config.hpp

all: $(CLIENT_LIB) $(CLIENT_BIN)
	@echo ""
	@echo "Built Remote JTAG Interface Tool:"
	@ls -lh $(CLIENT_BIN) $(CLIENT_LIB)

$(OUTDIR):
	@mkdir -p $(OUTDIR)

$(OUTDIR)/jlayer_client.o: $(SRCDIR)/jlayer_client.cpp $(HDRS) | $(OUTDIR)
	@echo "Compiling $< ..."
	$(CXX) $(CXXFLAGS) -I$(SRCDIR) -c -o $@ $<

$(CLIENT_LIB): $(OUTDIR)/jlayer_client.o
	@echo "Archiving $@ ..."
	$(AR) rcs $@ $<

$(CLIENT_BIN): $(SRCDIR)/jtag_client_main.cpp $(OUTDIR)/jlayer_client.o $(HDRS) | $(OUTDIR)
	@echo "Linking $@ ..."
	$(CXX) $(CXXFLAGS) -I$(SRCDIR) -o $@ $(SRCDIR)/jtag_client_main.cpp $(OUTDIR)/jlayer_client.o $(LDFLAGS)

install: $(CLIENT_BIN)
	install -d "$(DESTDIR)$(PREFIX)/bin"
	install -m 0755 "$(CLIENT_BIN)" "$(DESTDIR)$(PREFIX)/bin/stm32_remote_jtag$(EXE_EXT)"

clean:
	rm -rf $(OUTDIR)

.PHONY: all clean install
