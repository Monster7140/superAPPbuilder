# the windows test suite (run: make check)
TARGET = sgab_windows_tests
SGAB_TEST = $$PWD/../../../tests/test_windows.cpp
SGAB_TEST_LIBS = sgab_core
include($$PWD/../test.pri)
