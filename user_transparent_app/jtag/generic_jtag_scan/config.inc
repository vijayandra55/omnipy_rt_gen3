# ============================================================================
# Universal JTAG Chain Scanner — Include Paths & Libraries (included by Makefile)
# ============================================================================

LIB_ROOT   = ../../../user_transparent_lib
LIB_A      = $(LIB_ROOT)/lib/libomni_transparent.a

INCL_DIR  += .
INCL_DIR  += $(LIB_ROOT)

INCLUDE_DIR = $(INCL_DIR:%=-I%)

CONFIG_LIB := $(LIB_A) -pthread -lm
