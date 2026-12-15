# ============================================================================
# MLX90640 Simple Sample — Include Paths & Libraries (included by Makefile)
# ============================================================================

LIB_ROOT   = ../../../user_transparent_lib
LIB_A      = $(LIB_ROOT)/lib/libomni_transparent.a

INCL_DIR  += .
INCL_DIR  += ..
INCL_DIR  += $(LIB_ROOT)
INCL_DIR  += ../../common

INCLUDE_DIR = $(INCL_DIR:%=-I%)

ifeq ($(IS_WINDOWS),1)
  CONFIG_LIB := $(LIB_A) -lws2_32 -lm
else
  CONFIG_LIB := $(LIB_A) -pthread -lm
endif
