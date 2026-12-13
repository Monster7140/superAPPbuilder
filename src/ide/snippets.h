#pragma once
#include <QList>
#include <QString>

struct Snippet {
    QString title;
    QString code;
};

namespace Snippets {
// "Code blocks" ready to insert into the code panel, per language.
QList<Snippet> forLanguage(const QString &language);
// Event handler skeleton, e.g. handlerStub("vba", "btnSave", "clicked").
QString handlerStub(const QString &language, const QString &widget, const QString &event);
// Words offered by auto-completion (API + keywords).
QStringList completionWords(const QString &language);
QStringList keywords(const QString &language);
}
