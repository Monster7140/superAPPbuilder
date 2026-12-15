# Super GUI App Builder - no-LLM edition, qmake project. Open this file in Qt Creator (File > Open File
# or Project), pick a kit (for example "Desktop Qt 5.9 MinGW 32bit"), then Build and Run. Works offline.
# The same app without the language model: the AI data assistant is the built-in analysis engine in
# src/, and "Design with AI" is left out. Programs end up in <build folder>/bin.
SGAB_PARTS_DIR = qmake
SGAB_EXTRA_SUITES = smartengine
include(../qmake/parts.pri)
