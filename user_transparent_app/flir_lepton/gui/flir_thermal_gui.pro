QT += core gui widgets

TEMPLATE    = app
TARGET      = flir_thermal_gui
DESTDIR     = ../bin
OBJECTS_DIR = obj
MOC_DIR     = moc

CONFIG += c++17 warn_on
QMAKE_CXXFLAGS += -O2 -Wall -Wextra
QMAKE_CFLAGS   += -O2 -Wall -Wextra -std=c11

OMNI_LIB_ROOT = $$PWD/../../../user_transparent_lib
COMMON_DIR    = $$PWD/../../common

INCLUDEPATH += $$PWD $$OMNI_LIB_ROOT $$OMNI_LIB_ROOT/lib $$COMMON_DIR

win32 {
    CONFIG -= debug_and_release
    DEFINES += WIN32
    LIBS += $$OMNI_LIB_ROOT/lib/libomni_transparent.a -lws2_32 -lm
} else:unix {
    linux:DEFINES += LINUX
    LIBS += $$OMNI_LIB_ROOT/lib/libomni_transparent.a -lpthread -lm
}

HEADERS += \
    flir_spi_i2c_driver.h \
    thermal_worker.hpp \
    thermal_canvas.hpp \
    mainwindow.hpp

SOURCES += \
    flir_spi_i2c_driver.c \
    $$COMMON_DIR/thermal_utils.c \
    thermal_worker.cpp \
    thermal_canvas.cpp \
    mainwindow.cpp \
    main.cpp
