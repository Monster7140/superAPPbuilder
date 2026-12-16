# SuperGUIAppBuilder: the builder (designer). Start this one.
include($$PWD/../sgab.pri)
TEMPLATE = app
CONFIG += windows
TARGET = SuperGUIAppBuilder
DESTDIR = $$SGAB_BIN
INCLUDEPATH += $$SGAB_ROOT/src/ide
SOURCES += $$SGAB_ROOT/src/ide/main.cpp
sgabLink(sgab_ide sgab_core)
