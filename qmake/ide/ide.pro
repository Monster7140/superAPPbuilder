# sgab_ide: the designer windows (static library, used by the builder and the IDE tests)
include($$PWD/../sgab.pri)
TEMPLATE = lib
CONFIG += staticlib
TARGET = sgab_ide
DESTDIR = $$SGAB_LIB
INCLUDEPATH += $$SGAB_ROOT/src/ide

S = $$SGAB_ROOT/src/ide
SOURCES += \
    $$S/mainwindow.cpp $$S/designercanvas.cpp $$S/designerruler.cpp $$S/widgetpalette.cpp $$S/propertyeditor.cpp \
    $$S/codeeditor.cpp $$S/codepanel.cpp $$S/layoutcodepanel.cpp $$S/sheetbuilderdialog.cpp \
    $$S/datapanel.cpp $$S/importdialog.cpp $$S/exportexedialog.cpp $$S/snippets.cpp \
    $$S/snippetlibrary.cpp $$S/apicatalog.cpp $$S/aidesignerdialog.cpp $$S/icons.cpp
HEADERS += $$files($$S/*.h)
