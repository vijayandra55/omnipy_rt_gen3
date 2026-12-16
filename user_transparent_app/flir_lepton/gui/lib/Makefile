# ============================================================================
# OmniPy FLIR Lepton Driver C11 Library — Standalone Makefile
# Builds static (.a) and shared (.so / .dll) libraries with zero external deps
# ============================================================================

CC     ?= gcc
AR     ?= ar
RM     ?= rm -rf

OUTDIR := .obj
LIB    := libomni_flir

ifeq ($(TARGET_OS),win32)
  IS_WINDOWS := 1
else ifeq ($(TARGET_OS),linux)
  IS_WINDOWS := 0
else
  TARGET_MACHINE := $(shell $(CC) -dumpmachine 2>/dev/null)
  ifneq (,$(findstring mingw,$(TARGET_MACHINE))$(findstring msys,$(TARGET_MACHINE))$(findstring cygwin,$(TARGET_MACHINE))$(findstring windows,$(TARGET_MACHINE)))
    IS_WINDOWS := 1
  else ifeq ($(OS),Windows_NT)
    IS_WINDOWS := 1
  endif
endif

CFLAGS := -std=c11 -O2 -Wall -Wextra -I.
ifeq ($(IS_WINDOWS),1)
  CFLAGS   += -DWIN32
  LDFLAGS  := -lws2_32 -lm
  SHARED   := $(LIB).dll
else
  CFLAGS   += -DLINUX -fPIC
  LDFLAGS  := -lpthread -lm
  SHARED   := $(LIB).so
endif
STATIC := $(LIB).a

SRCS := \
	transport/ztransport.c \
	gpio/wiegand_gpio.c \
	i2c/i2c_common.c \
	i2c/i2c1/i2c1.c \
	spi/spi_common.c \
	spi/spi3/spi3.c \
	thermal_utils.c

OBJS := $(addprefix $(OUTDIR)/,$(notdir $(SRCS:.c=.o)))

.PHONY: all static shared clean

all: static shared

static: $(STATIC)

shared: $(SHARED)

$(STATIC): $(OBJS)
	$(AR) rcs $@ $^

$(SHARED): $(OBJS)
	$(CC) -shared -o $@ $^ $(LDFLAGS)

$(OUTDIR):
	@mkdir -p $(OUTDIR)

define COMPILE_C
$(OUTDIR)/$(notdir $(basename $(1))).o: $(1) | $(OUTDIR)
	$(CC) $(CFLAGS) -c $$< -o $$@
endef
$(foreach s,$(SRCS),$(eval $(call COMPILE_C,$(s))))

clean:
	$(RM) $(OUTDIR) $(LIB).a $(LIB).so $(LIB).dll
