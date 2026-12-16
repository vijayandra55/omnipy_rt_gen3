QT += core gui widgets

TEMPLATE    = app
TARGET      = omni_serial_terminal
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
    lib/uart/usart1/usart1.h \
    lib/rs485/usart2/rs485_usart2.h \
    serial_port_driver.h \
    custom_app_hooks.h \
    serial_worker.hpp \
    terminal_view.hpp \
    mainwindow.hpp

SOURCES += \
    lib/transport/ztransport.c \
    lib/uart/usart1/usart1.c \
    lib/rs485/usart2/rs485_usart2.c \
    serial_port_driver.c \
    custom_app_hooks.c \
    serial_worker.cpp \
    terminal_view.cpp \
    mainwindow.cpp \
    main.cpp
