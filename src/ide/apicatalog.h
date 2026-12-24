#pragma once
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

// What the code editor knows about the script API: the global objects (app, db, excel, analysis,
// report, auth), their methods and properties with parameter names and a one-line description,
// and the members of widget objects. Methods and parameter names are read from the real API
// classes (Qt meta objects), so the list always matches what scripts can call.
namespace ApiCatalog {

enum Kind { Keyword, Object, Method, Property, Widget, Snippet, Function, Table, Form, Word };

struct Member {
    QString name;        // as written in the given language (PascalCase in VBA / C#)
    Kind kind = Method;
    QString signature;   // e.g. "query(sql, params?)"
    QString returns;     // e.g. "list of rows"
    QString doc;         // one or two sentences
};

// Global API objects: app, db, excel, analysis, report, auth.
QStringList objects();
QString objectDoc(const QString &object);
// Members of a global API object, or of a widget (pass the widget's type id as widgetType and
// an empty object). Names follow the language's naming style.
QList<Member> members(const QString &object, const QString &language);
QList<Member> widgetMembers(const QString &widgetType, const QString &language);
QList<Member> formMembers(const QString &language);        // CustomerDialog.show(), .close(result) ...
// Global helper functions of the language (print, MsgBox, Worksheets, ...).
QList<Member> globals(const QString &language);
// Finds one member (case-insensitive); returns false if unknown.
bool find(const QString &object, const QString &member, const QString &language, Member *out,
          const QString &widgetType = QString());
// Name of a member in the style of the language (VBA / C#: Query, others: query).
QString styled(const QString &name, const QString &language);
QString kindName(Kind k);

}
