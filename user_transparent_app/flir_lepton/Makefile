# ============================================================================
# FLIR Lepton 80x60 Thermal Camera App — Makefile (cli config.opt/inc/src style)
# ============================================================================

CPP       = g++
CC        = gcc
RM        = rm

OUTDIR    = bin
OUTPUT    = flir_lepton_app
TARGET    = $(OUTDIR)/$(OUTPUT)

include config.opt
include config.inc
include config.src

MSG_COMPILING := Now compiling
MSG_LINKING   := Linking
MSG_CLEANING  := Cleaning

CF1       = -O2 -Wall -Wextra -Werror -std=c11 -pthread
CPPF1     = -O2 -Wall -Wextra -Werror -std=gnu++17 -pthread
LINKER    = $(if $(strip $(CPP_SRC)),$(CPP),$(CC))

####################################################################
ALLSRCBASE  := $(notdir $(basename $(SRC)))
ALLASMSBASE := $(notdir $(basename $(ASM_SRC)))
ALLCPPBASE  := $(notdir $(basename $(CPP_SRC)))

ALLOBJ      := $(addprefix $(OUTDIR)/, $(addsuffix .o, $(ALLSRCBASE)))
ALLOBJ      += $(addprefix $(OUTDIR)/, $(addsuffix .o, $(ALLASMSBASE)))
ALLOBJ      += $(addprefix $(OUTDIR)/, $(addsuffix .o, $(ALLCPPBASE)))

.PHONY: all run createdirs clean

all: createdirs $(LIB_A) $(TARGET)

$(LIB_A):
	$(MAKE) -C $(LIB_ROOT) static

####################################################################
$(TARGET): $(ALLOBJ) $(LIB_A)
	@echo "$(MSG_LINKING) $@"
	$(LINKER) $(ALLOBJ) -o $(TARGET) $(CONFIG_LIB)

####################################################################
# Compile: create object files from C source files.
define COMPILE_C_TEMPLATE
$(OUTDIR)/$(notdir $(basename $(1))).o : $(1) | createdirs
	@echo "$(MSG_COMPILING) $(1)"
	$(CC) -c $(CF1) $(CF2) $(INCLUDE_DIR) "$$<" -o "$$@"
endef
$(foreach src, $(SRC), $(eval $(call COMPILE_C_TEMPLATE, $(src))))

####################################################################
# Compile: create object files from C++ source files.
define COMPILE_CPP_TEMPLATE
$(OUTDIR)/$(notdir $(basename $(1))).o : $(1) | createdirs
	@echo "$(MSG_COMPILING) $(1)"
	$(CPP) -c $(CPPF1) $(CF2) $(INCLUDE_DIR) "$$<" -o "$$@"
endef
$(foreach src, $(CPP_SRC), $(eval $(call COMPILE_CPP_TEMPLATE, $(src))))

####################################################################
createdirs:
	@mkdir -p $(OUTDIR)

run: all
	./$(TARGET)

clean:
	@echo "$(MSG_CLEANING) $(OUTDIR)"
	$(RM) -rf $(OUTDIR)
