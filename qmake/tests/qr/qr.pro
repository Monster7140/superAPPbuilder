# the QR code test suite (run: make check)
TARGET = sgab_qr_tests
SGAB_TEST = $$PWD/../../../tests/test_qr.cpp
SGAB_TEST_LIBS = sgab_core
include($$PWD/../test.pri)
