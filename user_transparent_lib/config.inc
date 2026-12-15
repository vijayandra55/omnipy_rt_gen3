# ============================================================================
# user_transparent_lib — Include Paths & Linker Libraries
# ============================================================================

INCL_DIR += .
INCL_DIR += lib

INCLUDE_DIR = $(INCL_DIR:%=-I%)

CONFIG_LIB := -pthread -lm
