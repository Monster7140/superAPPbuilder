#pragma once
#include <QString>
#include <QStringList>

// Converts a script module from one language to another (JavaScript, Python, VBA, C#, Java,
// C++). See src/resources/convert.js. Statements that have no equivalent in the target
// language are kept as "TODO" comments holding the original code and listed in warnings.
namespace CodeConverter {

struct Result {
    bool ok = false;
    QString code;
    QStringList warnings;
    QString error;
};

Result convert(const QString &code, const QString &from, const QString &to, const QStringList &knownNames = QStringList(),
               const QString &moduleName = QString());

} // namespace CodeConverter
