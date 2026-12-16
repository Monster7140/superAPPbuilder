#pragma once
#include <QList>
#include <QString>

struct Snippet {
    QString title;
    QString code;
};

// A VS Code style snippet: typing its prefix offers it in auto-completion; the body can hold
// tab stops $1, $2 ..., placeholders ${1:default}, the final cursor position $0 and \$ for "$".
struct CodeSnippet {
    QString prefix;       // what you type, e.g. "fore" or "dbq"
    QString title;        // e.g. "Loop over query rows"
    QString category;     // Language, Database, Excel, Widgets, Dialogs, Report, Sign-in, Code blocks
    QString description;
    QString body;
};

namespace Snippets {
// Every snippet for a language: language constructs, API snippets and the code blocks.
QList<CodeSnippet> library(const QString &language);
// Snippets for one widget: its event handlers and its most used calls.
QList<CodeSnippet> forWidget(const QString &language, const QString &widget, const QString &type);
// The body as plain text: placeholders replaced by their default text, $0 / $1 removed.
QString plainBody(const QString &body);
// Escapes "$" and "}" in plain code so it can be used as a snippet body.
QString escapeBody(const QString &code);
// "Code blocks" ready to insert into the code panel, per language.
QList<Snippet> forLanguage(const QString &language);
// Event handler skeleton, e.g. handlerStub("vba", "btnSave", "clicked").
QString handlerStub(const QString &language, const QString &widget, const QString &event);
// Words offered by auto-completion (API + keywords).
QStringList completionWords(const QString &language);
QStringList keywords(const QString &language);
}
