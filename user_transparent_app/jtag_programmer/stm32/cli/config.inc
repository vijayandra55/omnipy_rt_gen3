# ============================================================================
# STM32 JTAG / SWD Programmer CLI — Self-Contained Include Paths & Libraries
# ============================================================================

INCL_DIR  += .
INCL_DIR  += lib

INCLUDE_DIR = $(INCL_DIR:%=-I%)

ifeq ($(IS_WINDOWS),1)
  CONFIG_LIB := -lws2_32 -lm
else
  CONFIG_LIB := -pthread -lm
endif
