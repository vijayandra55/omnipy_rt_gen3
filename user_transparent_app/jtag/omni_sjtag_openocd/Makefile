CC      ?= gcc
LIB_DIR  = ../../../user_transparent_lib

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
  CFLAGS   = -O2 -Wall -Wextra -Werror -std=c11 -DWIN32 -I$(LIB_DIR)
  LDFLAGS  = -lws2_32 -lm
else
  EXE_EXT :=
  CFLAGS   = -O2 -Wall -Wextra -Werror -std=c11 -pthread -DLINUX -I$(LIB_DIR)
  LDFLAGS  = -pthread -lm
endif

TARGET   = omni_sjtag_bridge$(EXE_EXT)

.PHONY: all clean

all: $(TARGET)

$(LIB_DIR)/lib/libomni_transparent.a:
	$(MAKE) -C $(LIB_DIR) static

$(TARGET): omni_sjtag_bridge.c $(LIB_DIR)/lib/libomni_transparent.a
	$(CC) $(CFLAGS) $< $(LIB_DIR)/lib/libomni_transparent.a -o $@ $(LDFLAGS)

clean:
	rm -f omni_sjtag_bridge omni_sjtag_bridge.exe
