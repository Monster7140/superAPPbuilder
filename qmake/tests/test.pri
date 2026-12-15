# One test program: set SGAB_TEST (the source file) and SGAB_TEST_LIBS, then include this file.
SGAB_DEPTH = ../../..   # <build>/qmake/tests/<suite>
include($$PWD/../sgab.pri)
TEMPLATE = app
CONFIG += console testcase no_testcase_installs
CONFIG -= app_bundle
QT += testlib
DESTDIR = $$SGAB_BIN
INCLUDEPATH += $$SGAB_ROOT/src/ide
SOURCES += $$SGAB_TEST
DEFINES += SGAB_TEST_DATA=\\\"$$SGAB_ROOT/tests/data\\\" SGAB_SOURCE_DIR=\\\"$$SGAB_ROOT\\\"
sgabLink($$SGAB_TEST_LIBS)
