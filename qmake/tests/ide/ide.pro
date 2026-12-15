# the ide test suite (run: make check)
TARGET = sgab_ide_tests
SGAB_TEST = $$PWD/../../../tests/test_ide.cpp
SGAB_TEST_LIBS = sgab_ide sgab_core
include($$PWD/../test.pri)
