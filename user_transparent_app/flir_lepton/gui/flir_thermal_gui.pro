QT += core gui widgets

TEMPLATE    = app
TARGET      = flir_thermal_gui
DESTDIR     = ../bin
OBJECTS_DIR = obj
MOC_DIR     = moc

CONFIG += c++17 warn_on
QMAKE_CXXFLAGS += -O2 -Wall -Wextra
QMAKE_CFLAGS   += -O2 -Wall -Wextra -std=c11

# 100% self-contained local library include paths (zero external repo dependencies)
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
    lib/omni_transparent.h \
    lib/transport/zproto_defs.h \
    lib/transport/ztransport.h \
    lib/gpio/wiegand_gpio.h \
    lib/i2c/i2c_common.h \
    lib/i2c/i2c1/i2c1.h \
    lib/spi/spi_common.h \
    lib/spi/spi3/spi3.h \
    lib/thermal_utils.h \
    flir_spi_i2c_driver.h \
    thermal_worker.hpp \
    thermal_canvas.hpp \
    mainwindow.hpp

SOURCES += \
    lib/transport/ztransport.c \
    lib/gpio/wiegand_gpio.c \
    lib/i2c/i2c_common.c \
    lib/i2c/i2c1/i2c1.c \
    lib/spi/spi_common.c \
    lib/spi/spi3/spi3.c \
    lib/thermal_utils.c \
    flir_spi_i2c_driver.c \
    thermal_worker.cpp \
    thermal_canvas.cpp \
    mainwindow.cpp \
    main.cpp
