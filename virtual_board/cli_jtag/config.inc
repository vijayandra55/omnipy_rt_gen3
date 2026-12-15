INCL_DIR += .

INCLUDE_DIR = $(INCL_DIR:%=-I%)

CONFIG_LIB := -pthread

CF1 = -std=c++17 -pthread -DNDEBUG -O2 -Wall -Wextra
