# the table test suite (run: make check)
TARGET = sgab_table_tests
SGAB_TEST = $$PWD/../../../tests/test_tables.cpp
SGAB_TEST_LIBS = sgab_core
include($$PWD/../test.pri)
