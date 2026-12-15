#pragma once
// App specs for the AI app designer.
//
// The AI never writes widgets, coordinates or handler code directly. It writes a small JSON
// "app spec" that says WHAT the form is for, in the words of the data:
//
//   { "title": "New customer", "table": "Customers", "mode": "add",
//     "items": [ {"kind": "heading", "text": "New customer"},
//                {"kind": "field", "column": "Customer", "required": true},
//                {"kind": "field", "column": "City"},
//                {"kind": "button", "text": "Save", "action": "save"},
//                {"kind": "grid", "table": "Customers"} ] }
//
// compile() checks every name against the widget registry and the real tables and columns
// (misspellings are corrected to the closest real name, things that cannot work are dropped with
// a note), lays the widgets out on a grid, binds them to the data and writes the working handler
// code (JavaScript, convertible to the other five languages). So whatever the model answers, the
// result is a valid form that the designer, the layout code and the runtime accept.
#include "project.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

class Database;

namespace AppSpec {

struct Compiled {
    bool ok = false;
    FormModel form;
    QString code;            // JavaScript handlers for the form (empty when nothing needs code)
    QJsonObject spec;        // the spec after repairs (what the preview shows; used for refinements)
    QStringList fixes;       // what was corrected or left out, in plain words
    QStringList errors;      // why nothing could be built (ok == false)
    QStringList summary;     // what the form does, in plain words, one line per feature
};

// What the model must answer: a JSON schema (llama-server enforces it with a grammar).
QJsonObject jsonSchema();
// The part of the prompt that explains the spec format, the item kinds and button actions.
QString guide();

// The specialized designer model (sgab-designer-*.gguf) was trained to write the spec with its keys in one
// fixed order. designerSchema() is that schema as JSON text (the order is kept, the grammar enforces it),
// and canonical() writes a spec in the same order and with the same keys, compact: the form shown to the
// model and the answers it was trained on look exactly alike.
QByteArray designerSchema();
QString canonical(const QJsonObject &spec);

// Finds the JSON object in a model answer (code fences, text around it, trailing commas,
// single quotes and comments are tolerated). Returns an empty object and *error when there is none.
QJsonObject parse(const QString &text, QString *error = 0);

// Validates, repairs and builds the form. replacingForm: name of the form this spec replaces
// (its own widget and form names may be reused). project: for unique names across forms.
Compiled compile(const QJsonObject &spec, Database *db, const Project &project, const QString &replacingForm = QString());

// A spec describing an existing form exactly (every widget keeps its place), so the AI can
// change hand-made forms too.
QJsonObject fromForm(const FormModel &form);

// The spec is kept as a one-line comment in the form's AI code module, so later requests
// ("make the chart a pie") start from it.
QString specComment(const QJsonObject &spec);
QJsonObject specFromCode(const QString &code);
QString moduleName(const QString &formName);   // "AI_" + form name

// Helpers (unit tested)
QString closestName(const QString &typed, const QStringList &names, int *distance = 0);
QString widgetTypeFor(const QString &typed);   // "textbox" -> LineEdit, "drop down" -> ComboBox, "" if unknown
QString identifier(const QString &text, const QString &fallback = QStringLiteral("Form"));   // "new customer!" -> NewCustomer

} // namespace AppSpec
