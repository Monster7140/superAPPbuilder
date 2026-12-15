# Super GUI App Builder - qmake project. Open this file in Qt Creator (File > Open File or Project),
# pick a kit (for example "Desktop Qt 5.9 MinGW 32bit"), then Build and Run. Works offline: it needs
# only Qt 5.7 ... 5.15 and its compiler, nothing is downloaded.
#
# Command line:  qmake superappbuilder.pro  then  mingw32-make (MinGW), nmake (MSVC) or make
# Programs end up in <build folder>/bin: SuperGUIAppBuilder, sgab_player and sgab_launcher.
# qmake options: CONFIG+=sgab_no_tests (skip the test programs), CONFIG+=sgab_no_llm (no-LLM edition;
# no-llm-edition/no-llm-edition.pro does the same). CMakeLists.txt builds the same programs.
SGAB_PARTS_DIR = qmake
sgab_no_llm: SGAB_EXTRA_SUITES = smartengine
include(qmake/parts.pri)
