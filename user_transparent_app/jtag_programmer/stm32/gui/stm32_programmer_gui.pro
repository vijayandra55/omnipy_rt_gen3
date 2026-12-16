QT += core gui widgets

TEMPLATE    = app
TARGET      = stm32_programmer_gui
DESTDIR     = ../bin
OBJECTS_DIR = obj
MOC_DIR     = moc

CONFIG += c++17 warn_on
QMAKE_CFLAGS   += -O2 -Wall -Wextra -std=c11
QMAKE_CXXFLAGS += -O2 -Wall -Wextra

# 100% self-contained local library include paths (zero external repo paths)
INCLUDEPATH += $$PWD $$PWD/lib

win32 {
    CONFIG -= debug_and_release
    DEFINES += WIN32
    LIBS += -lws2_32 -lm
} else:unix {
    linux:DEFINES += LINUX
    LIBS += -lpthread -lm
}

HEADERS += \
    lib/omni_stm32_sdk.h \
    lib/stm32_prog_engine.h \
    lib/transport/zproto_defs.h \
    lib/transport/ztransport.h \
    lib/gpio/wiegand_gpio.h \
    lib/jtag/swd.h \
    lib/jtag/jlayer.h \
    lib/jtag/jtag_prog.h \
    lib/jtag/sjtag.h \
    programmer_worker.hpp \
    mainwindow.hpp

SOURCES += \
    lib/transport/ztransport.c \
    lib/gpio/wiegand_gpio.c \
    lib/jtag/swd.c \
    lib/jtag/jlayer.c \
    lib/jtag/jtag_prog.c \
    lib/jtag/sjtag.c \
    lib/stm32_prog_engine.c \
    programmer_worker.cpp \
    mainwindow.cpp \
    main.cpp
