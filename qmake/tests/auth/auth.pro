# the auth test suite (run: make check)
TARGET = sgab_auth_tests
SGAB_TEST = $$PWD/../../../tests/test_auth.cpp
SGAB_TEST_LIBS = sgab_core
include($$PWD/../test.pri)
