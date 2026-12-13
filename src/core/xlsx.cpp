#include "xlsx.h"
#include "zip.h"

#include <QFile>
#include <QHash>
#include <QSet>
#include <QXmlStreamReader>
#include <QtMath>

int SheetData::columnCount() const
{
    int c = 0;
    foreach (const QVariantList &r, rows) c = qMax(c, r.size());
    return c;
}

QVariant SheetData::cell(int r, int c) const
{
    if (r < 0 || r >= rows.size()) return QVariant();
    const QVariantList &row = rows.at(r);
    return c >= 0 && c < row.size() ? row.at(c) : QVariant();
}

QStringList WorkbookData::sheetNames() const
{
    QStringList n;
    foreach (const SheetData &s, sheets) n << s.name;
    return n;
}

const SheetData *WorkbookData::sheet(const QString &name) const
{
    for (int i = 0; i < sheets.size(); ++i)
        if (sheets.at(i).name.compare(name, Qt::CaseInsensitive) == 0) return &sheets.at(i);
    return 0;
}

namespace Xlsx {

QString columnName(int col)
{
    QString s;
    ++col;
    while (col > 0) {
        int rem = (col - 1) % 26;
        s.prepend(QChar('A' + rem));
        col = (col - 1) / 26;
    }
    return s;
}

bool parseCellRef(const QString &ref, int &row, int &col)
{
    int i = 0;
    col = 0;
    while (i < ref.size() && ref.at(i).isLetter()) {
        col = col * 26 + (ref.at(i).toUpper().unicode() - 'A' + 1);
        ++i;
    }
    if (i == 0 || i == ref.size()) return false;
    bool ok = false;
    row = ref.mid(i).toInt(&ok) - 1;
    col -= 1;
    return ok && row >= 0 && col >= 0;
}

double toSerial(const QDateTime &dt)
{
    const QDate base(1899, 12, 30);
    double days = base.daysTo(dt.date());
    days += QTime(0, 0).msecsTo(dt.time()) / 86400000.0;
    return days;
}

QDateTime fromSerial(double serial, bool date1904)
{
    QDate base = date1904 ? QDate(1904, 1, 1) : QDate(1899, 12, 30);
    qint64 whole = qint64(qFloor(serial));
    double frac = serial - double(whole);
    qint64 ms = qRound64(frac * 86400000.0);
    return QDateTime(base.addDays(whole), QTime(0, 0)).addMSecs(ms);
}

namespace {

bool isDateFormatCode(QString code)
{
    if (code.isEmpty() || code.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) return false;
    QString clean;
    bool inQuote = false;
    for (int i = 0; i < code.size(); ++i) {
        QChar ch = code.at(i);
        if (inQuote) { if (ch == '"') inQuote = false; continue; }
        if (ch == '"') { inQuote = true; continue; }
        if (ch == '\\' || ch == '_' || ch == '*') { ++i; continue; }
        if (ch == '[') {
            int end = code.indexOf(']', i);
            QString inner = end > i ? code.mid(i + 1, end - i - 1).toLower() : QString();
            if (inner == "h" || inner == "hh" || inner == "m" || inner == "mm" || inner == "s" || inner == "ss") clean += inner;
            i = end < 0 ? code.size() : end;
            continue;
        }
        clean += ch.toLower();
    }
    // Only the first section (positive numbers) matters.
    clean = clean.section(';', 0, 0);
    return clean.contains('d') || clean.contains('y') || clean.contains('m') || clean.contains('h') || clean.contains('s');
}

bool isBuiltinDateFormat(int id)
{
    return (id >= 14 && id <= 22) || (id >= 27 && id <= 36) || (id >= 45 && id <= 47) || (id >= 50 && id <= 58);
}

QString attr(const QXmlStreamReader &x, const char *name)
{
    return x.attributes().value(QLatin1String(name)).toString();
}

// Reads text of all <t> children of the current element (handles rich text runs, skips phonetic runs).
QString readStringItem(QXmlStreamReader &x)
{
    QString text;
    const QString endName = x.name().toString();
    int phonetic = 0;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            if (x.name() == QLatin1String("rPh")) ++phonetic;
            else if (x.name() == QLatin1String("t") && phonetic == 0) text += x.readElementText();
        } else if (x.isEndElement()) {
            if (x.name() == QLatin1String("rPh")) --phonetic;
            else if (x.name() == endName) break;
        }
    }
    return text;
}

QString resolveTarget(const QString &target)
{
    if (target.startsWith('/')) return target.mid(1);
    QString t = target;
    if (t.startsWith(QLatin1String("../"))) return t.mid(3);
    return QStringLiteral("xl/") + t;
}

} // namespace

bool readData(const QByteArray &bytes, WorkbookData &out, QString *error)
{
    out.sheets.clear();
    Zip::Reader zip;
    if (!zip.setData(bytes)) {
        if (error) *error = zip.errorString();
        return false;
    }
    if (!zip.contains(QStringLiteral("xl/workbook.xml"))) {
        if (error) *error = QStringLiteral("Not an .xlsx workbook (xl/workbook.xml missing). Legacy .xls files must be saved as .xlsx first.");
        return false;
    }

    // Relationships: rId -> part path
    QHash<QString, QString> rels;
    {
        QXmlStreamReader x(zip.read(QStringLiteral("xl/_rels/workbook.xml.rels")));
        while (!x.atEnd()) {
            if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("Relationship"))
                rels.insert(attr(x, "Id"), resolveTarget(attr(x, "Target")));
        }
    }

    // Workbook: sheet list, date system
    struct SheetRef { QString name; QString path; };
    QList<SheetRef> refs;
    bool date1904 = false;
    {
        QXmlStreamReader x(zip.read(QStringLiteral("xl/workbook.xml")));
        while (!x.atEnd()) {
            if (x.readNext() != QXmlStreamReader::StartElement) continue;
            if (x.name() == QLatin1String("workbookPr")) {
                QString v = attr(x, "date1904");
                date1904 = (v == "1" || v.compare("true", Qt::CaseInsensitive) == 0);
            } else if (x.name() == QLatin1String("sheet")) {
                SheetRef r;
                r.name = attr(x, "name");
                QString rid;
                foreach (const QXmlStreamAttribute &a, x.attributes())
                    if (a.name() == QLatin1String("id")) rid = a.value().toString();
                r.path = rels.value(rid);
                if (!r.path.isEmpty()) refs << r;
            }
        }
    }

    // Shared strings
    QStringList shared;
    {
        QXmlStreamReader x(zip.read(QStringLiteral("xl/sharedStrings.xml")));
        while (!x.atEnd()) {
            if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("si"))
                shared << readStringItem(x);
        }
    }

    // Styles: which cellXfs indices are date formats
    QVector<bool> dateStyle;
    {
        QHash<int, QString> customFormats;
        QXmlStreamReader x(zip.read(QStringLiteral("xl/styles.xml")));
        bool inCellXfs = false;
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement()) {
                if (x.name() == QLatin1String("numFmt")) customFormats.insert(attr(x, "numFmtId").toInt(), attr(x, "formatCode"));
                else if (x.name() == QLatin1String("cellXfs")) inCellXfs = true;
                else if (inCellXfs && x.name() == QLatin1String("xf")) {
                    int id = attr(x, "numFmtId").toInt();
                    bool isDate = customFormats.contains(id) ? isDateFormatCode(customFormats.value(id)) : isBuiltinDateFormat(id);
                    dateStyle << isDate;
                }
            } else if (x.isEndElement() && x.name() == QLatin1String("cellXfs")) {
                inCellXfs = false;
            }
        }
    }

    foreach (const SheetRef &ref, refs) {
        SheetData sheet;
        sheet.name = ref.name;
        bool ok = false;
        QByteArray xml = zip.read(ref.path, &ok);
        if (!ok) { out.sheets << sheet; continue; }
        QXmlStreamReader x(xml);
        int currentRow = -1;
        int nextCol = 0;
        while (!x.atEnd()) {
            x.readNext();
            if (!x.isStartElement()) continue;
            if (x.name() == QLatin1String("mergeCell")) {
                QStringList parts = attr(x, "ref").split(':');
                int r1, c1, r2, c2;
                if (parts.size() == 2 && parseCellRef(parts.at(0), r1, c1) && parseCellRef(parts.at(1), r2, c2))
                    sheet.merges << QRect(QPoint(c1, r1), QPoint(c2, r2));
                continue;
            }
            if (x.name() == QLatin1String("row")) {
                QString r = attr(x, "r");
                currentRow = r.isEmpty() ? currentRow + 1 : r.toInt() - 1;
                nextCol = 0;
            } else if (x.name() == QLatin1String("c")) {
                QString ref = attr(x, "r");
                QString type = attr(x, "t");
                int style = attr(x, "s").toInt();
                int row = currentRow, col = nextCol;
                if (!ref.isEmpty()) parseCellRef(ref, row, col);
                if (row < 0) row = 0;
                nextCol = col + 1;
                QString raw;
                QString inlineText;
                bool hasInline = false;
                while (!x.atEnd()) {
                    x.readNext();
                    if (x.isStartElement()) {
                        if (x.name() == QLatin1String("v")) raw = x.readElementText();
                        else if (x.name() == QLatin1String("is")) { inlineText = readStringItem(x); hasInline = true; }
                    } else if (x.isEndElement() && x.name() == QLatin1String("c")) {
                        break;
                    }
                }
                QVariant value;
                if (type == QLatin1String("s")) {
                    int idx = raw.toInt();
                    if (idx >= 0 && idx < shared.size()) value = shared.at(idx);
                } else if (type == QLatin1String("inlineStr") || hasInline) {
                    value = inlineText;
                } else if (type == QLatin1String("str") || type == QLatin1String("e")) {
                    value = raw;
                } else if (type == QLatin1String("b")) {
                    value = (raw == QLatin1String("1"));
                } else if (type == QLatin1String("d")) {
                    QDateTime dt = QDateTime::fromString(raw, Qt::ISODate);
                    value = dt.time() == QTime(0, 0) ? QVariant(dt.date()) : QVariant(dt);
                } else if (!raw.isEmpty()) {
                    bool okNum = false;
                    double d = raw.toDouble(&okNum);
                    if (!okNum) value = raw;
                    else if (style >= 0 && style < dateStyle.size() && dateStyle.at(style)) {
                        if (d < 1.0 && d >= 0.0) value = fromSerial(d, false).time().toString(QStringLiteral("HH:mm:ss"));
                        else {
                            QDateTime dt = fromSerial(d, date1904);
                            value = dt.time() == QTime(0, 0) ? QVariant(dt.date()) : QVariant(dt);
                        }
                    } else value = d;
                }
                if (!value.isValid() || (value.type() == QVariant::String && value.toString().isEmpty())) continue;
                if (row >= 1048576 || col >= 16384) continue;
                if (sheet.rows.size() <= row) sheet.rows.resize(row + 1);
                QVariantList &r = sheet.rows[row];
                while (r.size() <= col) r << QVariant();
                r[col] = value;
            }
        }
        if (x.hasError() && error) *error = QStringLiteral("Sheet '%1': %2").arg(ref.name, x.errorString());
        out.sheets << sheet;
    }
    return true;
}

bool read(const QString &path, WorkbookData &out, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Cannot open %1: %2").arg(path, f.errorString());
        return false;
    }
    return readData(f.readAll(), out, error);
}

QStringList sheetNames(const QString &path, QString *error)
{
    WorkbookData wb;
    if (!read(path, wb, error)) return QStringList();
    return wb.sheetNames();
}

namespace {

QString xmlEscape(const QString &s)
{
    QString out;
    out.reserve(s.size() + 8);
    for (int i = 0; i < s.size(); ++i) {
        QChar c = s.at(i);
        ushort u = c.unicode();
        if (c == '&') out += QLatin1String("&amp;");
        else if (c == '<') out += QLatin1String("&lt;");
        else if (c == '>') out += QLatin1String("&gt;");
        else if (c == '"') out += QLatin1String("&quot;");
        else if (u < 0x20 && u != 0x9 && u != 0xA && u != 0xD) continue;   // invalid in XML 1.0
        else out += c;
    }
    return out;
}

QString safeSheetName(QString name, QSet<QString> &used)
{
    static const QString bad = QStringLiteral("[]:*?/\\");
    for (int i = 0; i < name.size(); ++i)
        if (bad.contains(name.at(i))) name[i] = '_';
    name = name.trimmed();
    if (name.isEmpty()) name = QStringLiteral("Sheet");
    name = name.left(31);
    QString candidate = name;
    int n = 2;
    while (used.contains(candidate.toLower())) {
        QString suffix = QStringLiteral(" (%1)").arg(n++);
        candidate = name.left(31 - suffix.size()) + suffix;
    }
    used.insert(candidate.toLower());
    return candidate;
}

} // namespace

bool write(const QString &path, const WorkbookData &wb, bool boldHeader, QString *error)
{
    Zip::Writer zip;
    QList<SheetData> sheets = wb.sheets;
    if (sheets.isEmpty()) { SheetData s; s.name = QStringLiteral("Sheet1"); sheets << s; }

    QString contentTypes = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>");
    QString wbXml = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><sheets>");
    QString wbRels = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");

    QSet<QString> used;
    for (int si = 0; si < sheets.size(); ++si) {
        const SheetData &s = sheets.at(si);
        const int idx = si + 1;
        QString name = safeSheetName(s.name, used);
        contentTypes += QStringLiteral("<Override PartName=\"/xl/worksheets/sheet%1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>").arg(idx);
        wbXml += QStringLiteral("<sheet name=\"%1\" sheetId=\"%2\" r:id=\"rId%2\"/>").arg(xmlEscape(name)).arg(idx);
        wbRels += QStringLiteral("<Relationship Id=\"rId%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet%1.xml\"/>").arg(idx);

        const int cols = s.columnCount();
        QVector<int> widths(cols, 8);
        for (int r = 0; r < s.rows.size() && r < 200; ++r)
            for (int c = 0; c < s.rows.at(r).size(); ++c) {
                QVariant v = s.rows.at(r).at(c);
                int len = v.type() == QVariant::Date ? 10 : v.type() == QVariant::DateTime ? 19 : v.toString().size();
                widths[c] = qBound(widths[c], len + 2, 60);
            }

        QString x;
        x.reserve(s.rows.size() * cols * 24 + 512);
        x += QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                            "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">");
        if (boldHeader && !s.rows.isEmpty())
            x += QStringLiteral("<sheetViews><sheetView workbookViewId=\"0\"><pane ySplit=\"1\" topLeftCell=\"A2\" activePane=\"bottomLeft\" state=\"frozen\"/></sheetView></sheetViews>");
        if (cols > 0) {
            x += QStringLiteral("<cols>");
            for (int c = 0; c < cols; ++c) x += QStringLiteral("<col min=\"%1\" max=\"%1\" width=\"%2\" customWidth=\"1\"/>").arg(c + 1).arg(widths.at(c));
            x += QStringLiteral("</cols>");
        }
        x += QStringLiteral("<sheetData>");
        for (int r = 0; r < s.rows.size(); ++r) {
            const QVariantList &row = s.rows.at(r);
            x += QStringLiteral("<row r=\"%1\">").arg(r + 1);
            const bool header = boldHeader && r == 0;
            for (int c = 0; c < row.size(); ++c) {
                const QVariant &v = row.at(c);
                if (v.isNull() || !v.isValid()) continue;
                QString ref = columnName(c) + QString::number(r + 1);
                QString style = header ? QStringLiteral(" s=\"3\"") : QString();
                switch (int(v.type())) {
                case QVariant::Int: case QVariant::UInt: case QVariant::LongLong: case QVariant::ULongLong: case QVariant::Double:
                    x += QStringLiteral("<c r=\"%1\"%2><v>%3</v></c>").arg(ref, style, QString::number(v.toDouble(), 'g', 15));
                    break;
                case QVariant::Bool:
                    x += QStringLiteral("<c r=\"%1\" t=\"b\"%2><v>%3</v></c>").arg(ref, style, v.toBool() ? "1" : "0");
                    break;
                case QVariant::Date:
                    x += QStringLiteral("<c r=\"%1\" s=\"1\"><v>%2</v></c>").arg(ref, QString::number(toSerial(QDateTime(v.toDate(), QTime(0, 0))), 'g', 15));
                    break;
                case QVariant::DateTime:
                    x += QStringLiteral("<c r=\"%1\" s=\"2\"><v>%2</v></c>").arg(ref, QString::number(toSerial(v.toDateTime()), 'g', 15));
                    break;
                default: {
                    QString text = v.toString();
                    QString space = (text.startsWith(' ') || text.endsWith(' ')) ? QStringLiteral(" xml:space=\"preserve\"") : QString();
                    x += QStringLiteral("<c r=\"%1\" t=\"inlineStr\"%2><is><t%3>%4</t></is></c>").arg(ref, style, space, xmlEscape(text));
                }
                }
            }
            x += QStringLiteral("</row>");
        }
        x += QStringLiteral("</sheetData>");
        if (!s.merges.isEmpty()) {
            x += QStringLiteral("<mergeCells count=\"%1\">").arg(s.merges.size());
            foreach (const QRect &m, s.merges)
                x += QStringLiteral("<mergeCell ref=\"%1%2:%3%4\"/>").arg(columnName(m.left())).arg(m.top() + 1).arg(columnName(m.right())).arg(m.bottom() + 1);
            x += QStringLiteral("</mergeCells>");
        }
        x += QStringLiteral("</worksheet>");
        zip.add(QStringLiteral("xl/worksheets/sheet%1.xml").arg(idx), x.toUtf8());
    }
    contentTypes += QStringLiteral("</Types>");
    wbXml += QStringLiteral("</sheets></workbook>");
    wbRels += QStringLiteral("<Relationship Id=\"rIdStyles\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/></Relationships>");

    const QString styles = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<numFmts count=\"1\"><numFmt numFmtId=\"164\" formatCode=\"yyyy-mm-dd hh:mm:ss\"/></numFmts>"
        "<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font><font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
        "<fills count=\"3\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>"
        "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFDDEBF7\"/><bgColor indexed=\"64\"/></patternFill></fill></fills>"
        "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
        "<cellXfs count=\"4\">"
        "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
        "<xf numFmtId=\"14\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>"
        "<xf numFmtId=\"164\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>"
        "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"2\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\"/>"
        "</cellXfs>"
        "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles>"
        "</styleSheet>");

    zip.add(QStringLiteral("[Content_Types].xml"), contentTypes.toUtf8());
    zip.add(QStringLiteral("_rels/.rels"), QByteArray(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
        "</Relationships>"));
    zip.add(QStringLiteral("xl/workbook.xml"), wbXml.toUtf8());
    zip.add(QStringLiteral("xl/_rels/workbook.xml.rels"), wbRels.toUtf8());
    zip.add(QStringLiteral("xl/styles.xml"), styles.toUtf8());
    if (!zip.save(path)) {
        if (error) *error = QStringLiteral("Cannot write %1").arg(path);
        return false;
    }
    return true;
}

} // namespace Xlsx
