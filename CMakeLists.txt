cmake_minimum_required(VERSION 3.5)
project(SuperGUIAppBuilder VERSION 1.0.0 LANGUAGES C CXX)

# Qt 5.7 or newer (Qt 5.7 .. 5.15 are supported; the code base sticks to the Qt 5.7 API).
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

option(SGAB_BUILD_TESTS "Build unit tests" ON)
option(SGAB_BUILD_IDE "Build the IDE and the runtime player" ON)
# The no-LLM edition (folder no-llm-edition): the same app without the language model. Its AI data
# assistant is the built-in analysis engine in no-llm-edition/src, and "Design with AI" is left out.
option(SGAB_NO_LLM "Build the no-LLM edition" OFF)

find_package(Qt5 5.7 REQUIRED COMPONENTS Core Gui Widgets Sql Qml PrintSupport Network)

if(MSVC)
  add_compile_options(/W3 /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

# 32-bit and 64-bit Windows are both supported (MinGW or MSVC kits). A 32-bit build runs on 32-bit
# and 64-bit Windows; let 32-bit programs use up to 4 GB on 64-bit Windows instead of 2 GB.
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  if(MSVC)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /LARGEADDRESSAWARE")
  elseif(MINGW)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--large-address-aware")
  endif()
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(STATUS "Super GUI App Builder: 32-bit build")
else()
  message(STATUS "Super GUI App Builder: 64-bit build")
endif()
add_definitions(-DQT_DEPRECATED_WARNINGS -DSGAB_VERSION="${PROJECT_VERSION}")

set(CORE_SOURCES
  src/core/zip.cpp
  src/core/xlsx.cpp
  src/core/csv.cpp
  src/core/database.cpp
  src/core/importer.cpp
  src/core/analyzer.cpp
  src/core/project.cpp
  src/core/widgetregistry.cpp
  src/core/widgetfactory.cpp
  src/core/chartwidget.cpp
  src/core/databinder.cpp
  src/core/transpiler.cpp src/core/rtranslator.cpp
  src/core/scriptapi.cpp
  src/core/scripthost.cpp
  src/core/pythonbridge.cpp
  src/core/report.cpp
  src/core/runtime.cpp
  src/core/navbar.cpp
  src/core/payload.cpp
  src/core/formcode.cpp
  src/core/extrawidgets.cpp
  src/core/sheetbuilder.cpp
  src/core/onefile.cpp
  src/core/codeconverter.cpp
  src/core/aiassistant.cpp
  src/core/aiactions.cpp
  src/core/aipanel.cpp
  src/core/appspec.cpp
  src/core/appdesigner.cpp
  src/core/theme.cpp
  src/core/iconset.cpp
  src/core/modernwidgets.cpp
  src/core/qrcode.cpp
  src/core/qrwidgets.cpp
  src/core/qr/qrcodegen.cpp
  src/core/qr/quirc_all.c
  src/core/auth.cpp
  src/core/loginwidgets.cpp
  src/core/winarch.cpp
  src/core/numberformat.cpp
  src/core/gridcolumns.cpp
  src/core/datagrid.cpp
  src/core/griddialogs.cpp
  src/core/tabletools.cpp
  src/core/tablemanager.cpp
  src/core/formulaengine.cpp
  src/core/spreadsheet.cpp
  src/core/winhello.cpp
  src/core/compat.h
  src/resources/resources.qrc
)

# reading QR codes from the camera must be quick in debug builds too; third-party code, no extra warnings
if(NOT MSVC)
  set_source_files_properties(src/core/qr/quirc_all.c PROPERTIES COMPILE_FLAGS "-O2 -w")
  set_source_files_properties(src/core/qrcode.cpp PROPERTIES COMPILE_FLAGS -O2)
endif()

if(SGAB_NO_LLM)
  add_definitions(-DSGAB_NO_LLM)
  list(APPEND CORE_SOURCES no-llm-edition/src/smartengine.cpp)
else()
  # face sign-in: the camera comes from Qt Multimedia
  find_package(Qt5 5.7 REQUIRED COMPONENTS Multimedia)
  list(APPEND CORE_SOURCES src/core/faceengine.cpp src/core/facesession.cpp src/core/facedialog.cpp)
  # run at a useful speed in debug builds too
  if(NOT MSVC)
    set_source_files_properties(src/core/faceengine.cpp PROPERTIES COMPILE_FLAGS -O3)
  endif()
endif()

add_library(sgab_core STATIC ${CORE_SOURCES})
target_include_directories(sgab_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
if(SGAB_NO_LLM)
  target_include_directories(sgab_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/no-llm-edition/src)
endif()
target_link_libraries(sgab_core PUBLIC Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Sql Qt5::Qml Qt5::PrintSupport Qt5::Network)
if(WIN32)
  target_link_libraries(sgab_core PUBLIC bcrypt crypt32)   # secure random salts and signatures, encrypted sign-in data
endif()
if(NOT SGAB_NO_LLM)
  target_link_libraries(sgab_core PUBLIC Qt5::Multimedia)
  # the face model lies next to the programs
  configure_file(src/resources/face/face.sgm ${CMAKE_CURRENT_BINARY_DIR}/face.sgm COPYONLY)
endif()

set(IDE_SOURCES
  src/ide/mainwindow.cpp
  src/ide/designercanvas.cpp
  src/ide/designerruler.cpp
  src/ide/widgetpalette.cpp
  src/ide/propertyeditor.cpp
  src/ide/codeeditor.cpp
  src/ide/codepanel.cpp
  src/ide/layoutcodepanel.cpp
  src/ide/sheetbuilderdialog.cpp
  src/ide/datapanel.cpp
  src/ide/importdialog.cpp
  src/ide/exportexedialog.cpp
  src/ide/snippets.cpp
  src/ide/snippetlibrary.cpp
  src/ide/apicatalog.cpp
  src/ide/aidesignerdialog.cpp
  src/ide/icons.cpp
)

if(SGAB_BUILD_IDE)
add_library(sgab_ide STATIC ${IDE_SOURCES})
target_include_directories(sgab_ide PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/ide)
target_link_libraries(sgab_ide PUBLIC sgab_core)

add_executable(SuperGUIAppBuilder WIN32 src/ide/main.cpp)
target_link_libraries(SuperGUIAppBuilder PRIVATE sgab_ide)

# The runtime player: the user's app is this binary plus an appended project payload.
add_executable(sgab_player WIN32 src/player/main.cpp)
target_link_libraries(sgab_player PRIVATE sgab_core)

# Single-file launcher: exported apps can be one .exe (launcher + compressed player, Qt DLLs
# and plugins). Plain C++ with no Qt; static C runtime on MSVC so it needs no DLL at all.
add_executable(sgab_launcher WIN32 src/launcher/launcher.cpp)
if(MSVC)
  target_compile_options(sgab_launcher PRIVATE $<$<CONFIG:Debug>:/MTd> $<$<NOT:$<CONFIG:Debug>>:/MT>)
elseif(MINGW)
  # MinGW: the entry point is wWinMain (-municode), and the C/C++ runtime is linked in (-static)
  # so the launcher needs no libgcc/libstdc++ DLL, like /MT on MSVC.
  set_property(TARGET sgab_launcher APPEND_STRING PROPERTY LINK_FLAGS " -municode -static")
endif()
add_dependencies(SuperGUIAppBuilder sgab_launcher sgab_player)
endif()

if(SGAB_BUILD_TESTS)
  find_package(Qt5 5.7 REQUIRED COMPONENTS Test)
  enable_testing()
  add_executable(sgab_tests tests/test_main.cpp)
  target_link_libraries(sgab_tests PRIVATE sgab_core Qt5::Test)
  target_compile_definitions(sgab_tests PRIVATE SGAB_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME sgab_tests COMMAND sgab_tests)
  set_tests_properties(sgab_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  add_executable(sgab_ai_tests tests/test_ai.cpp)
  target_link_libraries(sgab_ai_tests PRIVATE sgab_core Qt5::Test)
  target_compile_definitions(sgab_ai_tests PRIVATE SGAB_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
                                                   SGAB_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME sgab_ai_tests COMMAND sgab_ai_tests)
  set_tests_properties(sgab_ai_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  add_executable(sgab_auth_tests tests/test_auth.cpp)
  target_link_libraries(sgab_auth_tests PRIVATE sgab_core Qt5::Test)
  target_compile_definitions(sgab_auth_tests PRIVATE SGAB_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
                                                     SGAB_FACE_MODEL="${CMAKE_CURRENT_SOURCE_DIR}/src/resources/face/face.sgm")
  add_test(NAME sgab_auth_tests COMMAND sgab_auth_tests)
  set_tests_properties(sgab_auth_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  add_executable(sgab_windows_tests tests/test_windows.cpp)
  target_link_libraries(sgab_windows_tests PRIVATE sgab_core Qt5::Test)
  target_compile_definitions(sgab_windows_tests PRIVATE SGAB_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
                                                     SGAB_FACE_MODEL="${CMAKE_CURRENT_SOURCE_DIR}/src/resources/face/face.sgm")
  add_test(NAME sgab_windows_tests COMMAND sgab_windows_tests)
  set_tests_properties(sgab_windows_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  add_executable(sgab_table_tests tests/test_tables.cpp)
  target_link_libraries(sgab_table_tests PRIVATE sgab_core Qt5::Test)
  target_compile_definitions(sgab_table_tests PRIVATE SGAB_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME sgab_table_tests COMMAND sgab_table_tests)
  set_tests_properties(sgab_table_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  add_executable(sgab_qr_tests tests/test_qr.cpp)
  target_link_libraries(sgab_qr_tests PRIVATE sgab_core Qt5::Test)
  target_compile_definitions(sgab_qr_tests PRIVATE SGAB_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME sgab_qr_tests COMMAND sgab_qr_tests)
  set_tests_properties(sgab_qr_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  if(SGAB_NO_LLM)
    add_executable(sgab_smartengine_tests no-llm-edition/tests/test_smartengine.cpp)
    target_link_libraries(sgab_smartengine_tests PRIVATE sgab_core Qt5::Test)
    target_compile_definitions(sgab_smartengine_tests PRIVATE SGAB_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME sgab_smartengine_tests COMMAND sgab_smartengine_tests)
    set_tests_properties(sgab_smartengine_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
  if(SGAB_BUILD_IDE)
    add_executable(sgab_ide_tests tests/test_ide.cpp)
    target_link_libraries(sgab_ide_tests PRIVATE sgab_ide Qt5::Test)
    target_compile_definitions(sgab_ide_tests PRIVATE SGAB_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME sgab_ide_tests COMMAND sgab_ide_tests)
    set_tests_properties(sgab_ide_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_executable(sgab_aidesigner_tests tests/test_aidesigner.cpp)
    target_link_libraries(sgab_aidesigner_tests PRIVATE sgab_ide Qt5::Test)
    target_compile_definitions(sgab_aidesigner_tests PRIVATE SGAB_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME sgab_aidesigner_tests COMMAND sgab_aidesigner_tests)
    set_tests_properties(sgab_aidesigner_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
endif()
