# the ai test suite (run: make check)
TARGET = sgab_ai_tests
SGAB_TEST = $$PWD/../../../tests/test_ai.cpp
SGAB_TEST_LIBS = sgab_core
include($$PWD/../test.pri)
