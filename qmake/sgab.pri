# Settings shared by every part of the qmake build (see superappbuilder.pro).
# Works offline with only Qt 5.7 ... 5.15 and its compiler: MinGW 32-bit or 64-bit, MSVC 32-bit or 64-bit, GCC or Clang.

SGAB_ROOT = $$clean_path($$PWD/..)
# every part lives in <build>/qmake/<part>: programs go to <build>/bin (the builder needs the player
# and the launcher next to it), static libraries to <build>/lib
isEmpty(SGAB_DEPTH): SGAB_DEPTH = ../..
SGAB_BUILD = $$clean_path($$OUT_PWD/$$SGAB_DEPTH)
SGAB_BIN = $$SGAB_BUILD/bin
SGAB_LIB = $$SGAB_BUILD/lib

CONFIG += c++11 warn_on
CONFIG -= debug_and_release debug_and_release_target
QT += core gui widgets sql qml printsupport network

DEFINES += QT_DEPRECATED_WARNINGS SGAB_VERSION=\\\"1.0.0\\\"
INCLUDEPATH += $$SGAB_ROOT/src/core
DEPENDPATH += $$SGAB_ROOT/src/core

# the no-LLM edition (no-llm-edition/no-llm-edition.pro, or CONFIG+=sgab_no_llm on the qmake line)
sgab_no_llm: SGAB_NO_LLM = 1
equals(SGAB_NO_LLM, 1) {
    DEFINES += SGAB_NO_LLM
    INCLUDEPATH += $$SGAB_ROOT/no-llm-edition/src
} else {
    QT += multimedia   # the camera of face sign-in
}

msvc {
    QMAKE_CXXFLAGS += /utf-8
} else {
    QMAKE_CXXFLAGS += -Wno-unused-parameter
}

# 32-bit Windows programs may use up to 4 GB on 64-bit Windows
win32:contains(QT_ARCH, i386) {
    msvc: QMAKE_LFLAGS += /LARGEADDRESSAWARE
    else: QMAKE_LFLAGS += -Wl,--large-address-aware
}

OBJECTS_DIR = $$OUT_PWD/obj
MOC_DIR = $$OUT_PWD/moc
RCC_DIR = $$OUT_PWD/rcc

# link a program against the static libraries of this build (in order: sgab_ide needs sgab_core)
defineTest(sgabLink) {
    libs = $$1
    for(l, libs) {
        LIBS += -L$$SGAB_LIB -l$$l
        msvc: PRE_TARGETDEPS += $$SGAB_LIB/$${l}.lib
        else: PRE_TARGETDEPS += $$SGAB_LIB/lib$${l}.a
    }
    win32: LIBS += -lbcrypt -lcrypt32   # secure random salts and signatures, encrypted sign-in data
    export(LIBS)
    export(PRE_TARGETDEPS)
}
