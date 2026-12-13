#include "csv.h"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>

namespace Csv {

QChar detectDelimiter(const QString &sample)
{
    const QString firstLines = sample.left(4096);
    const QChar candidates[] = {',', ';', '\t', '|'};
    QChar best = ',';
    int bestCount = 0;
    for (int i = 0; i < 4; ++i) {
        int count = 0;
        bool inQuote = false;
        for (int k = 0; k < firstLines.size(); ++k) {
            QChar c = firstLines.at(k);
            if (c == '"') inQuote = !inQuote;
            else if (!inQuote && c == candidates[i]) ++count;
        }
        if (count > bestCount) { bestCount = count; best = candidates[i]; }
    }
    return best;
}

SheetData parse(const QString &textIn, QChar delimiter)
{
    QString text = textIn;
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
    if (delimiter.isNull()) delimiter = detectDelimiter(text);
    SheetData sheet;
    QVariantList row;
    QString field;
    bool inQuote = false;
    bool fieldStarted = false;
    const int n = text.size();
    for (int i = 0; i < n; ++i) {
        QChar c = text.at(i);
        if (inQuote) {
            if (c == '"') {
                if (i + 1 < n && text.at(i + 1) == '"') { field += '"'; ++i; }
                else inQuote = false;
            } else field += c;
            continue;
        }
        if (c == '"' && field.isEmpty()) { inQuote = true; fieldStarted = true; }
        else if (c == delimiter) { row << field; field.clear(); fieldStarted = false; }
        else if (c == '\r') { /* handled by \n */ }
        else if (c == '\n') {
            row << field;
            field.clear();
            fieldStarted = false;
            sheet.rows << row;
            row.clear();
        } else { field += c; fieldStarted = true; }
    }
    if (fieldStarted || !field.isEmpty() || !row.isEmpty()) { row << field; sheet.rows << row; }
    // Convert empty strings to null cells for consistency with the xlsx reader.
    for (int r = 0; r < sheet.rows.size(); ++r)
        for (int c = 0; c < sheet.rows[r].size(); ++c)
            if (sheet.rows[r][c].toString().isEmpty()) sheet.rows[r][c] = QVariant();
    return sheet;
}

bool read(const QString &path, SheetData &out, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QByteArray bytes = f.readAll();
    QString text = QString::fromUtf8(bytes);
    if (text.contains(QChar(0xFFFD))) text = QString::fromLocal8Bit(bytes);   // not UTF-8
    out = parse(text);
    out.name = QFileInfo(path).completeBaseName();
    return true;
}

bool write(const QString &path, const SheetData &sheet, QChar delimiter, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QString out;
    foreach (const QVariantList &row, sheet.rows) {
        QStringList cells;
        foreach (const QVariant &v, row) {
            QString s = v.type() == QVariant::Date ? v.toDate().toString(Qt::ISODate) : v.toString();
            if (s.contains(delimiter) || s.contains('"') || s.contains('\n') || s.contains('\r'))
                s = '"' + QString(s).replace("\"", "\"\"") + '"';
            cells << s;
        }
        out += cells.join(delimiter) + "\r\n";
    }
    f.write("\xEF\xBB\xBF");
    f.write(out.toUtf8());
    return f.commit();
}

} // namespace Csv
