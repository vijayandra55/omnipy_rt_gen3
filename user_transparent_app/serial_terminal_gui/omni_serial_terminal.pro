QT += core gui widgets

TEMPLATE    = app
TARGET      = omni_serial_terminal
DESTDIR     = ../bin
OBJECTS_DIR = obj
MOC_DIR     = moc

CONFIG += c++17 warn_on
QMAKE_CXXFLAGS += -O2 -Wall -Wextra
QMAKE_CFLAGS   += -O2 -Wall -Wextra -std=c11

OMNI_LIB_ROOT = $$PWD/../../user_transparent_lib

INCLUDEPATH += $$PWD $$OMNI_LIB_ROOT $$OMNI_LIB_ROOT/lib

win32 {
    CONFIG -= debug_and_release
    DEFINES += WIN32
    LIBS += $$OMNI_LIB_ROOT/lib/libomni_transparent.a -lws2_32 -lm
} else:unix {
    linux:DEFINES += LINUX
    LIBS += $$OMNI_LIB_ROOT/lib/libomni_transparent.a -lpthread -lm
}

HEADERS += \
    serial_port_driver.h \
    custom_app_hooks.h \
    serial_worker.hpp \
    terminal_view.hpp \
    mainwindow.hpp

SOURCES += \
    serial_port_driver.c \
    custom_app_hooks.c \
    serial_worker.cpp \
    terminal_view.cpp \
    mainwindow.cpp \
    main.cpp
