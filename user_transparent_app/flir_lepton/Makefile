# ============================================================================
# FLIR Lepton 80x60 Thermal Camera App — Makefile (cli config.opt/inc/src style)
# ============================================================================

CPP       ?= g++
CC        ?= gcc
RM        ?= rm

# Cross-platform target OS detection (native Windows/Linux, MinGW cross-compile, or TARGET_OS=win32|linux)
ifeq ($(TARGET_OS),win32)
  IS_WINDOWS := 1
else ifeq ($(TARGET_OS),linux)
  IS_WINDOWS := 0
else
  TARGET_MACHINE := $(shell $(CC) -dumpmachine 2>/dev/null)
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

OUTDIR    = bin
OUTPUT    = flir_lepton_app
TARGET    = $(OUTDIR)/$(OUTPUT)$(EXE_EXT)

include config.opt
include config.inc
include config.src

MSG_COMPILING := Now compiling
MSG_LINKING   := Linking
MSG_CLEANING  := Cleaning

ifeq ($(IS_WINDOWS),1)
  CF1       = -O2 -Wall -Wextra -Werror -std=c11 -DWIN32
  CPPF1     = -O2 -Wall -Wextra -Werror -std=gnu++17 -DWIN32
else
  CF1       = -O2 -Wall -Wextra -Werror -std=c11 -pthread -DLINUX
  CPPF1     = -O2 -Wall -Wextra -Werror -std=gnu++17 -pthread -DLINUX
endif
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
