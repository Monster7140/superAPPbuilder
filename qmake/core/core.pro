# sgab_core: the engine shared by the builder, the player and the tests (static library)
include($$PWD/../sgab.pri)
TEMPLATE = lib
CONFIG += staticlib
TARGET = sgab_core
DESTDIR = $$SGAB_LIB

S = $$SGAB_ROOT/src/core
SOURCES += \
    $$S/zip.cpp $$S/xlsx.cpp $$S/csv.cpp $$S/database.cpp $$S/importer.cpp $$S/analyzer.cpp \
    $$S/project.cpp $$S/widgetregistry.cpp $$S/widgetfactory.cpp $$S/chartwidget.cpp $$S/databinder.cpp \
    $$S/transpiler.cpp $$S/rtranslator.cpp $$S/scriptapi.cpp $$S/scripthost.cpp $$S/pythonbridge.cpp $$S/report.cpp \
    $$S/runtime.cpp $$S/navbar.cpp $$S/payload.cpp $$S/formcode.cpp $$S/extrawidgets.cpp $$S/sheetbuilder.cpp \
    $$S/onefile.cpp $$S/codeconverter.cpp $$S/aiassistant.cpp $$S/aiactions.cpp $$S/aipanel.cpp \
    $$S/appspec.cpp $$S/appdesigner.cpp $$S/theme.cpp $$S/iconset.cpp $$S/modernwidgets.cpp \
    $$S/qrcode.cpp $$S/qrwidgets.cpp $$S/qr/qrcodegen.cpp $$S/qr/quirc_all.c \
    $$S/auth.cpp $$S/loginwidgets.cpp $$S/winarch.cpp $$S/winhello.cpp \
    $$S/numberformat.cpp $$S/gridcolumns.cpp $$S/datagrid.cpp $$S/griddialogs.cpp \
    $$S/tabletools.cpp $$S/tablemanager.cpp $$S/formulaengine.cpp $$S/spreadsheet.cpp
HEADERS += $$files($$S/*.h)
RESOURCES += $$SGAB_ROOT/src/resources/resources.qrc

equals(SGAB_NO_LLM, 1) {
    SOURCES += $$SGAB_ROOT/no-llm-edition/src/smartengine.cpp
    HEADERS += $$SGAB_ROOT/no-llm-edition/src/smartengine.h
    HEADERS -= $$S/facedialog.h $$S/facesession.h $$S/faceengine.h
} else {
    SOURCES += $$S/faceengine.cpp $$S/facesession.cpp $$S/facedialog.cpp
    # the face model lies next to the programs
    !exists($$SGAB_BIN): mkpath($$SGAB_BIN)
    FACE_IN = $$system_path($$SGAB_ROOT/src/resources/face/face.sgm)
    FACE_OUT = $$system_path($$SGAB_BIN/face.sgm)
    QMAKE_POST_LINK += $$QMAKE_COPY $$shell_quote($$FACE_IN) $$shell_quote($$FACE_OUT)
}
