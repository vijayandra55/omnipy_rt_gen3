INCL_DIR += .

INCLUDE_DIR = $(INCL_DIR:%=-I%)

ifeq ($(IS_WINDOWS),1)
  CONFIG_LIB := -lws2_32
  CF1 = -std=c++17 -DNDEBUG -O2 -Wall -Wextra -DWIN32
else
  CONFIG_LIB := -pthread
  CF1 = -std=c++17 -pthread -DNDEBUG -O2 -Wall -Wextra -DLINUX
endif
