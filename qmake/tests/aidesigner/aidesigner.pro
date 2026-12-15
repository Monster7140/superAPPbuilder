# the aidesigner test suite (run: make check)
TARGET = sgab_aidesigner_tests
SGAB_TEST = $$PWD/../../../tests/test_aidesigner.cpp
SGAB_TEST_LIBS = sgab_ide sgab_core
include($$PWD/../test.pri)
