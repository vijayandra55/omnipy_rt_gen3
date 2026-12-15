QT += core gui widgets

TEMPLATE = app
TARGET   = omni_jtag_programmer_gui
DESTDIR  = ../bin
OBJECTS_DIR = obj
MOC_DIR     = moc

CONFIG += c++17 warn_on
QMAKE_CXXFLAGS += -O2 -Wall -Wextra

OMNI_LIB_ROOT = $$PWD/../../../user_transparent_lib

INCLUDEPATH += $$OMNI_LIB_ROOT $$OMNI_LIB_ROOT/lib

win32 {
    CONFIG -= debug_and_release
    LIBS += $$OMNI_LIB_ROOT/lib/libomni_transparent.a -lws2_32 -lm
} else {
    LIBS += $$OMNI_LIB_ROOT/lib/libomni_transparent.a -lpthread -lm
}

HEADERS += \
    worker.hpp \
    mainwindow.hpp

SOURCES += \
    main.cpp \
    worker.cpp \
    mainwindow.cpp
