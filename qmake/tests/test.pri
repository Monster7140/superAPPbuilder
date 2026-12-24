# One test program: set SGAB_TEST (the source file) and SGAB_TEST_LIBS, then include this file.
SGAB_DEPTH = ../../..   # <build>/qmake/tests/<suite>
include($$PWD/../sgab.pri)
TEMPLATE = app
CONFIG += console
# "make check" runs the test. On Windows qmake's own check target breaks when an sh.exe (e.g. Git's)
# is on PATH, so there the program is started by its full path with forward slashes, which both cmd
# and sh accept.
win32 {
    check.commands = $$SGAB_BIN/$${TARGET}.exe
    QMAKE_EXTRA_TARGETS += check
} else {
    CONFIG += testcase no_testcase_installs
}
CONFIG -= app_bundle
QT += testlib
DESTDIR = $$SGAB_BIN
INCLUDEPATH += $$SGAB_ROOT/src/ide
SOURCES += $$SGAB_TEST
DEFINES += SGAB_TEST_DATA=\\\"$$SGAB_ROOT/tests/data\\\" SGAB_SOURCE_DIR=\\\"$$SGAB_ROOT\\\" \
    SGAB_FACE_MODEL=\\\"$$SGAB_ROOT/src/resources/face/face.sgm\\\"
sgabLink($$SGAB_TEST_LIBS)
