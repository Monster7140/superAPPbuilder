# sgab_launcher: the start-up part of a single-file app. Plain C++, no Qt, and no DLLs at all:
# the C/C++ runtime is linked in (-static on MinGW, /MT on MSVC). Must stay next to the builder.
include($$PWD/../sgab.pri)
TEMPLATE = app
CONFIG -= qt
CONFIG += windows
QT =
TARGET = sgab_launcher
DESTDIR = $$SGAB_BIN
SOURCES += $$SGAB_ROOT/src/launcher/launcher.cpp
win32 {
    msvc {
        QMAKE_CFLAGS_RELEASE -= -MD
        QMAKE_CFLAGS_RELEASE += -MT
        QMAKE_CXXFLAGS_RELEASE -= -MD
        QMAKE_CXXFLAGS_RELEASE += -MT
        QMAKE_CXXFLAGS_RELEASE_WITH_DEBUGINFO -= -MD
        QMAKE_CXXFLAGS_RELEASE_WITH_DEBUGINFO += -MT
        QMAKE_CFLAGS_DEBUG -= -MDd
        QMAKE_CFLAGS_DEBUG += -MTd
        QMAKE_CXXFLAGS_DEBUG -= -MDd
        QMAKE_CXXFLAGS_DEBUG += -MTd
    } else {
        # the entry point is wWinMain
        QMAKE_LFLAGS += -municode -static
    }
}
