# Super GUI App Builder - no-LLM edition.
#
#   cmake -S no-llm-edition -B build-nollm -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-nollm
#   cd build-nollm && ctest
#
# The programs are built in build-nollm/sgab. This edition is the same app (same sources, same
# features) without the language model: its AI data assistant is the built-in analysis engine in
# src/, nothing is downloaded, and "Design with AI" is left out. Building the main folder with
# -DSGAB_NO_LLM=ON gives the same result.
cmake_minimum_required(VERSION 3.5)
project(SuperGUIAppBuilderNoLLM LANGUAGES C CXX)
set(SGAB_NO_LLM ON CACHE BOOL "Build the no-LLM edition" FORCE)
enable_testing()
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/.. sgab)
