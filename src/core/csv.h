#pragma once
#include "xlsx.h"

namespace Csv {
// Detects the delimiter (, ; tab |), handles quotes, BOM and CRLF. Cells are QString.
bool read(const QString &path, SheetData &out, QString *error = 0);
SheetData parse(const QString &text, QChar delimiter = QChar());
QChar detectDelimiter(const QString &sample);
bool write(const QString &path, const SheetData &sheet, QChar delimiter = ',', QString *error = 0);
}
