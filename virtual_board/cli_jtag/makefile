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

OUTDIR   := bin
OUTPUT   := cli_jtag
TARGET   := $(OUTDIR)/$(OUTPUT)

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
