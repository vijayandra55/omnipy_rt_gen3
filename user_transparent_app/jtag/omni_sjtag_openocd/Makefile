CC      ?= gcc
LIB_DIR  = ../../../user_transparent_lib
CFLAGS   = -O2 -Wall -Wextra -Werror -std=c11 -I$(LIB_DIR)
LDFLAGS  = -pthread -lm
TARGET   = omni_sjtag_bridge

.PHONY: all clean

all: $(TARGET)

$(LIB_DIR)/lib/libomni_transparent.a:
	$(MAKE) -C $(LIB_DIR) static

$(TARGET): omni_sjtag_bridge.c $(LIB_DIR)/lib/libomni_transparent.a
	$(CC) $(CFLAGS) $< $(LIB_DIR)/lib/libomni_transparent.a -o $@ $(LDFLAGS)

clean:
	rm -f $(TARGET)
