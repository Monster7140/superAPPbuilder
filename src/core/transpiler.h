#pragma once
#include <QString>
#include <QStringList>

// Source-to-source translators that let users script the app in VBA, C#, Java, C++ and R.
// Every translator produces ES5 JavaScript that runs in the same QJSEngine as JavaScript
// modules, keeps the line numbering of the source (error messages point at the user's line)
// and relies on the runtime shims in prelude() (MsgBox, Console.WriteLine, System.out.println,
// std::cout, List/Dictionary/HashMap, string helpers...).
//
// The translators support the scripting subset of each language that is useful for
// event handlers and data processing: functions/methods, variables, if/else, loops
// (for, foreach, while, do), switch / Select Case, try/catch, collections, string and math
// helpers, plus the app/db/excel/analysis/report API. They are not full compilers:
// user-defined classes/generics/templates/pointers are not supported (class wrappers are
// flattened so their methods become global functions).
namespace Transpiler {

struct Result {
    QString js;
    QStringList errors;
    QStringList warnings;
    bool ok() const { return errors.isEmpty(); }
};

Result toJavaScript(const QString &code, const QString &language, const QStringList &knownNames = QStringList());
Result fromVba(const QString &code, const QStringList &knownNames = QStringList());
Result fromCFamily(const QString &code, const QString &language, const QStringList &knownNames = QStringList());
Result fromR(const QString &code, const QStringList &knownNames = QStringList());

// The R functions that can be used in modules, as "name(argument,argument,...)" (rlang.js has the code).
QStringList rFunctionList();

// ES5 runtime shims shared by all translated languages.
QString prelude();

// Normalized handler key: "btnSave_Click" and "btnsave_clicked" -> "btnsave_clicked".
QString handlerKey(const QString &functionName);

} // namespace Transpiler
