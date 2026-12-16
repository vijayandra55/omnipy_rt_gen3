QT += core gui widgets

TEMPLATE    = app
TARGET      = signal_generator_gui
DESTDIR     = ../bin
OBJECTS_DIR = obj
MOC_DIR     = moc

CONFIG += c++17 warn_on
QMAKE_CFLAGS   += -O2 -Wall -Wextra -std=c11
QMAKE_CXXFLAGS += -O2 -Wall -Wextra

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
    lib/omni_siggen_sdk.h \
    lib/transport/zproto_defs.h \
    lib/transport/ztransport.h \
    lib/dac/dac_common.h \
    lib/adc/adc_common.h \
    siggen_worker.hpp \
    scope_widget.hpp \
    lut_editor_dialog.hpp \
    mainwindow.hpp

SOURCES += \
    lib/transport/ztransport.c \
    lib/dac/dac_common.c \
    lib/adc/adc_common.c \
    siggen_worker.cpp \
    scope_widget.cpp \
    lut_editor_dialog.cpp \
    mainwindow.cpp \
    main.cpp
