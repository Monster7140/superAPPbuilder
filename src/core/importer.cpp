#include "importer.h"
#include "csv.h"

#include <QFileInfo>
#include <QLocale>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QtMath>

namespace Importer {

namespace {

bool isPlaceholder(const QString &s)
{
    static const QStringList ph = QStringList() << "-" << "--" << "n/a" << "na" << "null" << "none" << "#n/a" << "#div/0!"
                                                << "#value!" << "#ref!" << "#name?" << "#num!" << "#null!" << "nan";
    return ph.contains(s.trimmed().toLower());
}

bool isEmptyCell(const QVariant &v)
{
    if (!v.isValid() || v.isNull()) return true;
    if (v.type() == QVariant::String) return v.toString().trimmed().isEmpty();
    return false;
}

bool parseDateText(const QString &s, QVariant &out)
{
    QString t = s.trimmed();
    if (t.size() < 8 || t.size() > 25 || !t.at(0).isDigit()) return false;
    static const char *dateFormats[] = {"yyyy-MM-dd", "yyyy/MM/dd", "yyyy.MM.dd", 0};
    for (int i = 0; dateFormats[i]; ++i) {
        QDate d = QDate::fromString(t, QLatin1String(dateFormats[i]));
        if (d.isValid()) { out = d; return true; }
    }
    static const char *dtFormats[] = {"yyyy-MM-dd HH:mm:ss", "yyyy-MM-dd HH:mm", "yyyy-MM-ddTHH:mm:ss", "yyyy/MM/dd HH:mm:ss", "yyyy/MM/dd HH:mm", 0};
    for (int i = 0; dtFormats[i]; ++i) {
        QDateTime d = QDateTime::fromString(t, QLatin1String(dtFormats[i]));
        if (d.isValid()) { out = d; return true; }
    }
    return false;
}

enum Kind { KEmpty, KInt, KReal, KBool, KDate, KDateTime, KText };

Kind kindOf(const QVariant &v)
{
    if (isEmptyCell(v)) return KEmpty;
    switch (int(v.type())) {
    case QVariant::Bool: return KBool;
    case QVariant::Int: case QVariant::LongLong: case QVariant::UInt: case QVariant::ULongLong: return KInt;
    case QVariant::Double: {
        double d = v.toDouble();
        return (d == qFloor(d) && qAbs(d) < 9.0e15) ? KInt : KReal;
    }
    case QVariant::Date: return KDate;
    case QVariant::DateTime: return KDateTime;
    default: break;
    }
    QString s = v.toString();
    if (isPlaceholder(s)) return KEmpty;
    double d;
    if (parseNumber(s, d)) return (d == qFloor(d) && qAbs(d) < 9.0e15 && !s.contains('.') && !s.contains('%')) ? KInt : KReal;
    QVariant dt;
    if (parseDateText(s, dt)) return dt.type() == QVariant::Date ? KDate : KDateTime;
    return KText;
}

} // namespace

bool parseNumber(const QString &text, double &out)
{
    QString s = text.trimmed();
    if (s.isEmpty() || s.size() > 32) return false;
    bool negative = false;
    if (s.startsWith('(') && s.endsWith(')')) { negative = true; s = s.mid(1, s.size() - 2).trimmed(); }
    static const QString currency = QStringLiteral("$€£¥₩₹");
    while (!s.isEmpty() && currency.contains(s.at(0))) s.remove(0, 1);
    while (!s.isEmpty() && currency.contains(s.at(s.size() - 1))) s.chop(1);
    s = s.trimmed();
    if (s.startsWith('-')) { negative = !negative; s = s.mid(1).trimmed(); while (!s.isEmpty() && currency.contains(s.at(0))) s.remove(0, 1); }
    else if (s.startsWith('+')) s = s.mid(1);
    bool percent = false;
    if (s.endsWith('%')) { percent = true; s.chop(1); s = s.trimmed(); }
    if (s.isEmpty()) return false;
    // Leading zeros ("00123") are identifiers/zip codes, keep them as text.
    if (s.size() > 1 && s.at(0) == '0' && s.at(1).isDigit()) return false;
    static const QRegularExpression plain(QStringLiteral("^(\\d+\\.?\\d*|\\.\\d+)([eE][-+]?\\d+)?$"));
    static const QRegularExpression grouped(QStringLiteral("^\\d{1,3}(,\\d{3})+(\\.\\d+)?$"));
    if (grouped.match(s).hasMatch()) s.remove(',');
    else if (!plain.match(s).hasMatch()) return false;
    QString digits = s;
    digits.remove('.');
    if (digits.size() > 15 && !s.contains('e', Qt::CaseInsensitive)) return false;   // long IDs / card numbers
    bool ok = false;
    double d = QLocale::c().toDouble(s, &ok);
    if (!ok) return false;
    if (percent) d /= 100.0;
    out = negative ? -d : d;
    return true;
}

int detectHeaderRow(const SheetData &sheet)
{
    const int limit = qMin(sheet.rows.size(), 30);
    int maxNe = 0, firstNonEmpty = -1;
    QVector<int> ne(limit, 0);
    for (int r = 0; r < limit; ++r) {
        foreach (const QVariant &v, sheet.rows.at(r)) if (!isEmptyCell(v)) ne[r]++;
        maxNe = qMax(maxNe, ne[r]);
        if (ne[r] > 0 && firstNonEmpty < 0) firstNonEmpty = r;
    }
    if (maxNe == 0) return 0;
    const int need = qMax(1, int(qCeil(maxNe * 0.6)));
    for (int r = 0; r < qMin(limit, 20); ++r) {
        if (ne[r] < need) continue;
        int texts = 0;
        QSet<QString> seen;
        bool unique = true;
        foreach (const QVariant &v, sheet.rows.at(r)) {
            if (isEmptyCell(v)) continue;
            if (v.type() == QVariant::String) {
                double d;
                if (!parseNumber(v.toString(), d)) ++texts;
            }
            QString key = v.toString().trimmed().toLower();
            if (seen.contains(key)) unique = false;
            seen.insert(key);
        }
        if (texts >= qCeil(ne[r] * 0.8) && (unique || seen.size() >= qCeil(ne[r] * 0.75))) return r;
        // A fully numeric/date row before any text row means the sheet has no header.
        if (texts == 0) return -1;
    }
    return firstNonEmpty < 0 ? 0 : firstNonEmpty;
}

QString sanitizeName(const QString &name, const QString &fallback)
{
    QString out;
    bool lastUnderscore = false;
    foreach (QChar c, name.trimmed()) {
        if (c.isLetterOrNumber()) { out += c; lastUnderscore = false; }
        else if (!lastUnderscore) { out += '_'; lastUnderscore = true; }
    }
    while (out.startsWith('_')) out.remove(0, 1);
    while (out.endsWith('_')) out.chop(1);
    if (out.isEmpty()) out = fallback;
    if (out.at(0).isDigit()) out.prepend(QStringLiteral("c_"));
    static const QStringList reserved = QStringList() << "select" << "from" << "where" << "table" << "order" << "group" << "index"
                                                      << "insert" << "update" << "delete" << "values" << "and" << "or" << "not" << "null";
    if (reserved.contains(out.toLower()) || out == QLatin1String("_id")) out += QStringLiteral("_");
    return out;
}

QStringList makeColumnNames(const QVariantList &headerCells, int columnCount)
{
    QStringList names;
    QSet<QString> used;
    used.insert(QStringLiteral("_id"));
    for (int c = 0; c < columnCount; ++c) {
        QVariant v = c < headerCells.size() ? headerCells.at(c) : QVariant();
        QString raw = v.type() == QVariant::Date ? v.toDate().toString(QStringLiteral("yyyy_MM_dd")) : v.toString();
        QString base = sanitizeName(raw, QStringLiteral("col_") + Xlsx::columnName(c));
        QString name = base;
        int n = 2;
        while (used.contains(name.toLower())) name = QStringLiteral("%1_%2").arg(base).arg(n++);
        used.insert(name.toLower());
        names << name;
    }
    return names;
}

QString inferType(const QVector<QVariant> &values)
{
    bool any = false, allInt = true, allNum = true, allDate = true, allDateish = true, allBool = true;
    foreach (const QVariant &v, values) {
        Kind k = kindOf(v);
        if (k == KEmpty) continue;
        any = true;
        if (k != KInt) allInt = false;
        if (k != KInt && k != KReal) allNum = false;
        if (k != KDate) allDate = false;
        if (k != KDate && k != KDateTime) allDateish = false;
        if (k != KBool) allBool = false;
    }
    if (!any) return QStringLiteral("TEXT");
    if (allBool || allInt) return QStringLiteral("INTEGER");
    if (allNum) return QStringLiteral("REAL");
    if (allDate) return QStringLiteral("DATE");
    if (allDateish) return QStringLiteral("DATETIME");
    return QStringLiteral("TEXT");
}

QVariant convertValue(const QVariant &v, const QString &type)
{
    if (isEmptyCell(v)) return QVariant();
    if (type == QLatin1String("INTEGER") || type == QLatin1String("REAL")) {
        if (v.type() == QVariant::Bool) return v.toBool() ? 1 : 0;
        double d;
        if (v.type() == QVariant::String) {
            if (isPlaceholder(v.toString()) || !parseNumber(v.toString(), d)) return QVariant();
        } else d = v.toDouble();
        if (type == QLatin1String("INTEGER")) return qint64(d);
        return d;
    }
    if (type == QLatin1String("DATE") || type == QLatin1String("DATETIME")) {
        QVariant dv = v;
        if (v.type() == QVariant::String) {
            if (isPlaceholder(v.toString()) || !parseDateText(v.toString(), dv)) return QVariant();
        }
        if (dv.type() == QVariant::Date) return dv.toDate().toString(Qt::ISODate);
        QDateTime dt = dv.toDateTime();
        return type == QLatin1String("DATE") ? dt.date().toString(Qt::ISODate) : dt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    }
    switch (int(v.type())) {
    case QVariant::Date: return v.toDate().toString(Qt::ISODate);
    case QVariant::DateTime: return v.toDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    case QVariant::Bool: return v.toBool() ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
    case QVariant::Double: return QString::number(v.toDouble(), 'g', 15);
    default: return v.toString();
    }
}

SheetData prepareSheet(const SheetData &in, const ImportOptions &opts)
{
    SheetData s = in;
    if (opts.fillMerged) {
        foreach (const QRect &m, s.merges) {
            QVariant v = s.cell(m.top(), m.left());
            if (!v.isValid()) continue;
            // a single-row banner (title merged across the table, nothing else in that row) is not data:
            // filling it would make it look like a header row
            if (m.height() == 1 && m.width() > 1) {
                const QVariantList row = s.rows.value(m.top());
                bool alone = true;
                for (int c = 0; c < row.size() && alone; ++c)
                    if ((c < m.left() || c > m.right()) && !row.at(c).toString().trimmed().isEmpty()) alone = false;
                if (alone) continue;
            }
            for (int r = m.top(); r <= m.bottom(); ++r) {
                if (s.rows.size() <= r) s.rows.resize(r + 1);
                QVariantList &row = s.rows[r];
                while (row.size() <= m.right()) row << QVariant();
                for (int c = m.left(); c <= m.right(); ++c) row[c] = v;
            }
        }
    }
    QString range = opts.range.trimmed().toUpper().remove('$');
    if (!range.isEmpty()) {
        QStringList parts = range.split(':');
        int r1 = 0, c1 = 0, r2 = s.rows.size() - 1, c2 = 16383;
        Xlsx::parseCellRef(parts.at(0), r1, c1);
        if (parts.size() > 1) Xlsx::parseCellRef(parts.at(1), r2, c2);
        QVector<QVariantList> rows;
        for (int r = r1; r <= r2 && r < s.rows.size(); ++r) rows << s.rows.at(r).mid(c1, c2 - c1 + 1);
        s.rows = rows;
        s.merges.clear();
    }
    if (opts.skipEmptyColumns) {
        int cols = s.columnCount();
        QList<int> keep;
        for (int c = 0; c < cols; ++c)
            for (int r = 0; r < s.rows.size(); ++r)
                if (!isEmptyCell(s.cell(r, c))) { keep << c; break; }
        if (keep.size() < cols) {
            for (int r = 0; r < s.rows.size(); ++r) {
                QVariantList nr;
                foreach (int c, keep) nr << s.cell(r, c);
                s.rows[r] = nr;
            }
        }
    }
    return s;
}

ImportResult importSheet(Database &db, const SheetData &sheetIn, const ImportOptions &opts, const QString &sourceFile)
{
    const SheetData sheet = prepareSheet(sheetIn, opts);
    ImportResult res;
    res.sheet = sheet.name;
    res.table = opts.tableName.isEmpty() ? sanitizeName(sheet.name, QStringLiteral("sheet")) : opts.tableName;
    if (!db.isOpen()) { res.error = QStringLiteral("Database is not open"); return res; }

    const int headerRows = qBound(0, opts.headerRows, 5);
    int header = headerRows == 0 ? -1 : (opts.headerRow >= 0 ? opts.headerRow : detectHeaderRow(sheet));
    if (opts.headerRow < 0 && headerRows > 1 && header >= 0) {
        // auto-detection finds the header row closest to the data; a multi-row header ends there
        auto hasNumber = [&sheet](int r) {
            foreach (const QVariant &v, sheet.rows.value(r)) {
                if (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong) return true;
            }
            return false;
        };
        while (header > 0 && hasNumber(header + headerRows - 1) && !hasNumber(header - 1)) --header;
    }
    res.headerRow = header;
    const int firstData = header < 0 ? 0 : header + headerRows;

    // Effective column range: drop trailing columns that are empty in header and data.
    int cols = 0;
    for (int r = qMax(0, header); r < sheet.rows.size(); ++r) {
        const QVariantList &row = sheet.rows.at(r);
        for (int c = row.size() - 1; c >= cols; --c)
            if (!isEmptyCell(row.at(c))) { cols = c + 1; break; }
    }
    if (cols == 0) { res.error = QStringLiteral("Sheet '%1' is empty").arg(sheet.name); return res; }

    QVariantList headerCells = header >= 0 && header < sheet.rows.size() ? sheet.rows.at(header) : QVariantList();
    if (headerRows > 1 && header >= 0) {
        // Multi-row header: group captions are carried to the right over blank cells, then the
        // rows are joined per column ("2024" + "Q1" -> "2024 Q1").
        QVector<QStringList> parts(cols);
        for (int hr = header; hr < header + headerRows && hr < sheet.rows.size(); ++hr) {
            QString carry;
            for (int c = 0; c < cols; ++c) {
                QString t = sheet.cell(hr, c).toString().trimmed();
                if (t.isEmpty() && hr < header + headerRows - 1) t = carry; else carry = t;
                if (!t.isEmpty() && (parts[c].isEmpty() || parts[c].last() != t)) parts[c] << t;
            }
        }
        headerCells.clear();
        for (int c = 0; c < cols; ++c) headerCells << parts[c].join(QStringLiteral(" "));
    }
    res.columns = makeColumnNames(headerCells, cols);

    QVector<QVariantList> data;
    for (int r = firstData; r < sheet.rows.size(); ++r) {
        const QVariantList &row = sheet.rows.at(r);
        bool empty = true;
        for (int c = 0; c < row.size() && c < cols; ++c) if (!isEmptyCell(row.at(c))) { empty = false; break; }
        if (empty && opts.stopAtBlankRow && !data.isEmpty()) break;
        if (!empty) data << row;
    }
    if (opts.addSourceColumns) {
        // _file / _sheet go first so combined tables read naturally
        QString file = opts.sourceLabel.isEmpty() ? QFileInfo(sourceFile).fileName() : opts.sourceLabel;
        res.columns.prepend(QStringLiteral("_sheet"));
        res.columns.prepend(QStringLiteral("_file"));
        for (int i = 0; i < data.size(); ++i) { data[i].prepend(sheet.name); data[i].prepend(file); }
        cols += 2;
    }

    for (int c = 0; c < cols; ++c) {
        QVector<QVariant> values;
        values.reserve(data.size());
        foreach (const QVariantList &row, data) values << (c < row.size() ? row.at(c) : QVariant());
        res.types << inferType(values);
    }

    const QString qt = Database::quoteIdent(res.table);
    db.transaction();
    bool exists = db.hasTable(res.table);
    if (exists && opts.replace) {
        db.query(QStringLiteral("DROP TABLE %1").arg(qt));
        exists = false;
    }
    if (!exists) {
        QStringList defs;
        if (opts.addIdColumn) defs << QStringLiteral("\"_id\" INTEGER PRIMARY KEY AUTOINCREMENT");
        for (int c = 0; c < cols; ++c) defs << QStringLiteral("%1 %2").arg(Database::quoteIdent(res.columns.at(c)), res.types.at(c));
        QueryResult cr = db.query(QStringLiteral("CREATE TABLE %1 (%2)").arg(qt, defs.join(", ")));
        if (!cr.ok()) { db.rollback(); res.error = cr.error; return res; }
    } else {
        QStringList existing = db.columnNames(res.table, true);
        QStringList lowerExisting;
        foreach (const QString &e, existing) lowerExisting << e.toLower();
        for (int c = 0; c < cols; ++c)
            if (!lowerExisting.contains(res.columns.at(c).toLower()))
                db.query(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3").arg(qt, Database::quoteIdent(res.columns.at(c)), res.types.at(c)));
    }

    QStringList quoted, marks;
    foreach (const QString &c, res.columns) { quoted << Database::quoteIdent(c); marks << QStringLiteral("?"); }
    QSqlQuery ins(db.connection());
    if (!ins.prepare(QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)").arg(qt, quoted.join(", "), marks.join(", ")))) {
        db.rollback();
        res.error = ins.lastError().text();
        return res;
    }
    foreach (const QVariantList &row, data) {
        for (int c = 0; c < cols; ++c) ins.bindValue(c, convertValue(c < row.size() ? row.at(c) : QVariant(), res.types.at(c)));
        if (!ins.exec()) { db.rollback(); res.error = ins.lastError().text(); return res; }
        ++res.rows;
    }
    db.commit();
    db.recordSource(res.table, sourceFile, sheet.name, header, res.rows);
    db.notifyChanged(res.table);
    return res;
}

QList<ImportResult> importCombined(Database &db, const QList<SheetRef> &sheets, const QString &table, const ImportOptions &optsIn, QString *error)
{
    QList<ImportResult> results;
    QMap<QString, WorkbookData> cache;
    bool first = true;
    foreach (const SheetRef &ref, sheets) {
        if (!cache.contains(ref.file)) {
            WorkbookData wb;
            QString err;
            if (!readAny(ref.file, wb, &err)) {
                if (error) *error += QStringLiteral("%1: %2\n").arg(ref.file, err);
                continue;
            }
            cache.insert(ref.file, wb);
        }
        const SheetData *sh = cache[ref.file].sheet(ref.sheet);
        if (!sh) { if (error) *error += QStringLiteral("%1: no sheet '%2'\n").arg(ref.file, ref.sheet); continue; }
        ImportOptions o = optsIn;
        o.tableName = table;
        o.replace = first && optsIn.replace;   // first sheet may replace, the rest append
        o.addSourceColumns = true;
        ImportResult r = importSheet(db, *sh, o, ref.file);
        results << r;
        if (r.ok()) first = false;
    }
    return results;
}

bool readAny(const QString &path, WorkbookData &out, QString *error)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("csv") || suffix == QLatin1String("tsv") || suffix == QLatin1String("txt")) {
        SheetData s;
        if (!Csv::read(path, s, error)) return false;
        out.sheets.clear();
        out.sheets << s;
        return true;
    }
    if (suffix == QLatin1String("xls")) {
        if (error) *error = QStringLiteral("Legacy .xls (Excel 97-2003) is not supported. Open it in Excel/LibreOffice and save as .xlsx.");
        return false;
    }
    return Xlsx::read(path, out, error);
}

QList<ImportResult> importFile(Database &db, const QString &path, const QStringList &onlySheets, const QString &tablePrefix,
                               bool replace, QString *error)
{
    QList<ImportResult> results;
    WorkbookData wb;
    if (!readAny(path, wb, error)) return results;
    foreach (const SheetData &s, wb.sheets) {
        if (!onlySheets.isEmpty()) {
            bool wanted = false;
            foreach (const QString &n, onlySheets) if (n.compare(s.name, Qt::CaseInsensitive) == 0) wanted = true;
            if (!wanted) continue;
        }
        bool empty = true;
        foreach (const QVariantList &r, s.rows) { foreach (const QVariant &v, r) if (!isEmptyCell(v)) { empty = false; break; } if (!empty) break; }
        if (empty) continue;
        ImportOptions o;
        o.replace = replace;
        o.tableName = sanitizeName(tablePrefix + s.name, QStringLiteral("sheet"));
        results << importSheet(db, s, o, QFileInfo(path).absoluteFilePath());
    }
    return results;
}

static SheetData resultToSheet(const QueryResult &r, const QString &name, const QStringList &types)
{
    SheetData s;
    s.name = name;
    QVariantList header;
    QList<int> keep;
    for (int c = 0; c < r.columns.size(); ++c) {
        if (r.columns.at(c) == QLatin1String("_id")) continue;
        keep << c;
        header << r.columns.at(c);
    }
    s.rows << header;
    foreach (const QVariantList &row, r.rows) {
        QVariantList out;
        foreach (int c, keep) {
            QVariant v = row.at(c);
            QString t = c < types.size() ? types.at(c).toUpper() : QString();
            if (!v.isNull() && t == QLatin1String("DATE")) {
                QDate d = QDate::fromString(v.toString(), Qt::ISODate);
                if (d.isValid()) v = d;
            } else if (!v.isNull() && t == QLatin1String("DATETIME")) {
                QDateTime d = QDateTime::fromString(v.toString(), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
                if (d.isValid()) v = d;
            }
            out << v;
        }
        s.rows << out;
    }
    return s;
}

SheetData tableToSheet(Database &db, const QString &table, const QString &sheetName)
{
    QStringList types;
    QStringList cols;
    foreach (const ColumnDef &c, db.columns(table)) { types << c.type; cols << Database::quoteIdent(c.name); }
    QueryResult r = db.query(QStringLiteral("SELECT %1 FROM %2").arg(cols.isEmpty() ? QStringLiteral("*") : cols.join(", "), Database::quoteIdent(table)));
    return resultToSheet(r, sheetName.isEmpty() ? table : sheetName, types);
}

SheetData queryToSheet(Database &db, const QString &sql, const QString &sheetName, QString *error)
{
    QueryResult r = db.query(sql);
    if (!r.ok() && error) *error = r.error;
    return resultToSheet(r, sheetName, QStringList());
}

bool writeWorkbook(const QString &path, const WorkbookData &wb, QString *error)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("csv") || suffix == QLatin1String("tsv")) {
        if (wb.sheets.isEmpty()) { if (error) *error = QStringLiteral("Nothing to export"); return false; }
        return Csv::write(path, wb.sheets.first(), suffix == QLatin1String("tsv") ? QLatin1Char('\t') : QLatin1Char(','), error);
    }
    return Xlsx::write(path, wb, true, error);
}

bool exportTables(Database &db, const QStringList &tables, const QString &path, QString *error)
{
    WorkbookData wb;
    foreach (const QString &t, tables) {
        if (!db.hasTable(t)) { if (error) *error = QStringLiteral("No such table: %1").arg(t); return false; }
        wb.sheets << tableToSheet(db, t);
    }
    return writeWorkbook(path, wb, error);
}

bool exportSource(Database &db, const QString &sourceFile, const QString &path, QString *error)
{
    WorkbookData wb;
    const QString wanted = QFileInfo(sourceFile).fileName();
    foreach (const QVariant &v, db.sources()) {
        QVariantMap m = v.toMap();
        QString f = m.value("file").toString();
        if (f == sourceFile || QFileInfo(f).fileName().compare(wanted, Qt::CaseInsensitive) == 0) {
            QString table = m.value("table").toString();
            if (db.hasTable(table)) wb.sheets << tableToSheet(db, table, m.value("sheet").toString());
        }
    }
    if (wb.sheets.isEmpty()) {
        if (error) *error = QStringLiteral("No tables were imported from %1").arg(sourceFile);
        return false;
    }
    return writeWorkbook(path, wb, error);
}

} // namespace Importer
