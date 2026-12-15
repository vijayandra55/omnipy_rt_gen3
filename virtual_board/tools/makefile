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
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pthread
PREFIX   ?= /usr/local

SRCDIR     := src
OUTDIR     := bin
CLIENT_BIN := $(OUTDIR)/stm32_remote_jtag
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
	$(CXX) $(CXXFLAGS) -I$(SRCDIR) -o $@ $(SRCDIR)/jtag_client_main.cpp $(OUTDIR)/jlayer_client.o

install: $(CLIENT_BIN)
	install -d "$(DESTDIR)$(PREFIX)/bin"
	install -m 0755 "$(CLIENT_BIN)" "$(DESTDIR)$(PREFIX)/bin/stm32_remote_jtag"

clean:
	rm -rf $(OUTDIR)

.PHONY: all clean install
