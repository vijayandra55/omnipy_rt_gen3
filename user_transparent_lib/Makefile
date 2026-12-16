# ============================================================================
# OmniPy Transparent User Library — Makefile (cli config.opt/inc/src style)
# Keeps user_transparent_lib/ clean with a single `lib/` directory.
# ============================================================================

CPP       ?= g++
CC        ?= gcc
AR        ?= ar
RM        = rm

OUTDIR    = lib/.obj
OUTPUT    = libomni_transparent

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
  EXE_EXT   := .exe
  SHARED_SO := lib/$(OUTPUT).dll
else
  EXE_EXT   :=
  SHARED_SO := lib/$(OUTPUT).so
endif

STATIC_A  = lib/$(OUTPUT).a
TEST_BIN  = lib/test/run_tests$(EXE_EXT)

include config.opt
include config.inc
include config.src

MSG_COMPILING := Now compiling
MSG_LINKING   := Building library
MSG_CLEANING  := Cleaning build outputs

####################################################################
ALLSRCBASE  := $(notdir $(basename $(SRC)))
ALLASMSBASE := $(notdir $(basename $(ASM_SRC)))
ALLCPPBASE  := $(notdir $(basename $(CPP_SRC)))

ALLOBJ      := $(addprefix $(OUTDIR)/, $(addsuffix .o, $(ALLSRCBASE)))
ALLOBJ      += $(addprefix $(OUTDIR)/, $(addsuffix .o, $(ALLASMSBASE)))
ALLOBJ      += $(addprefix $(OUTDIR)/, $(addsuffix .o, $(ALLCPPBASE)))

.PHONY: all static shared test createdirs clean

all: createdirs $(STATIC_A) $(SHARED_SO)

static: createdirs $(STATIC_A)

shared: createdirs $(SHARED_SO)

####################################################################
$(STATIC_A): $(ALLOBJ)
	@echo "$(MSG_LINKING) $@"
	$(AR) rcs $@ $(ALLOBJ)

$(SHARED_SO): $(ALLOBJ)
	@echo "$(MSG_LINKING) $@"
	$(CC) -shared -o $@ $(ALLOBJ) $(CONFIG_LIB)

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
	$(CPP) -c $(CF1) $(CF2) $(INCLUDE_DIR) "$$<" -o "$$@"
endef
$(foreach src, $(CPP_SRC), $(eval $(call COMPILE_CPP_TEMPLATE, $(src))))

####################################################################
$(TEST_BIN): lib/test/test_all.c $(STATIC_A)
	@echo "$(MSG_COMPILING) lib/test/test_all.c"
	$(CC) $(CF1) $(CF2) $(INCLUDE_DIR) lib/test/test_all.c $(STATIC_A) -o $@ $(CONFIG_LIB)

test: $(TEST_BIN)
	./$(TEST_BIN)

createdirs:
	@mkdir -p $(OUTDIR)

clean:
	@echo "$(MSG_CLEANING)"
	$(RM) -rf $(OUTDIR) $(STATIC_A) lib/$(OUTPUT).so lib/$(OUTPUT).dll lib/test/run_tests lib/test/run_tests.exe
