# sgab_player: the runtime that exported apps are made of. Must stay next to the builder.
include($$PWD/../sgab.pri)
TEMPLATE = app
CONFIG += windows
TARGET = sgab_player
DESTDIR = $$SGAB_BIN
SOURCES += $$SGAB_ROOT/src/player/main.cpp
sgabLink(sgab_core)
