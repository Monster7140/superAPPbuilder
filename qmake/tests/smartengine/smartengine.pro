# the built-in analysis engine of the no-LLM edition
TARGET = sgab_smartengine_tests
SGAB_TEST = $$PWD/../../../no-llm-edition/tests/test_smartengine.cpp
SGAB_TEST_LIBS = sgab_core
include($$PWD/../test.pri)
