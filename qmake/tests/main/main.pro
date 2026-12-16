# the main test suite (run: make check)
TARGET = sgab_tests
SGAB_TEST = $$PWD/../../../tests/test_main.cpp
SGAB_TEST_LIBS = sgab_core
include($$PWD/../test.pri)
