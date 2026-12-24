#include "xlsx.h"
#include "zip.h"
#include "formulaengine.h"
#include "numberformat.h"

#include <QFile>
#include <QHash>
#include <QSet>
#include <QXmlStreamReader>
#include <QtMath>
#include <QColor>
#include <QMap>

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

// <color rgb="FF112233"/> or <color theme="4" tint="-0.25"/> -> #RRGGBB ("" = automatic)
QString readColor(const QXmlStreamReader &x, const QStringList &theme)
{
    QString rgb = attr(x, "rgb");
    if (rgb.size() == 8) rgb = rgb.mid(2);
    const QString t = attr(x, "theme"), indexed = attr(x, "indexed");
    if (rgb.isEmpty() && !t.isEmpty()) rgb = theme.value(t.toInt());
    if (rgb.isEmpty() && !indexed.isEmpty()) {
        static const char *basic[] = { "000000", "FFFFFF", "FF0000", "00FF00", "0000FF", "FFFF00", "FF00FF", "00FFFF" };
        const int i = indexed.toInt();
        if (i >= 0 && i < 16) rgb = QLatin1String(basic[i % 8]);
    }
    if (rgb.size() != 6) return QString();
    QColor c(QLatin1Char('#') + rgb);
    const double tint = attr(x, "tint").toDouble();
    if (tint != 0 && c.isValid()) {
        const double l = c.lightnessF();
        c.setHslF(qMax(0.0, double(c.hslHueF())), c.hslSaturationF(), qBound(0.0, tint < 0 ? l * (1 + tint) : l * (1 - tint) + tint, 1.0));
    }
    return c.isValid() ? c.name().toUpper() : QString();
}

QString builtinFormat(int id)
{
    switch (id) {
    case 1: return QStringLiteral("0");
    case 2: return QStringLiteral("0.00");
    case 3: return QStringLiteral("#,##0");
    case 4: return QStringLiteral("#,##0.00");
    case 5: case 6: return QStringLiteral("$#,##0;-$#,##0");
    case 7: case 8: return QStringLiteral("$#,##0.00;-$#,##0.00");
    case 9: return QStringLiteral("0%");
    case 10: return QStringLiteral("0.00%");
    case 11: return QStringLiteral("0.00E+00");
    case 15: return QStringLiteral("d-mmm-yy");
    case 16: return QStringLiteral("d-mmm");
    case 17: return QStringLiteral("mmm-yy");
    case 37: case 38: return QStringLiteral("#,##0;(#,##0)");
    case 39: case 40: return QStringLiteral("#,##0.00;(#,##0.00)");
    case 44: return QStringLiteral("$#,##0.00;($#,##0.00);\"-\"");
    case 49: return QStringLiteral("@");
    }
    return QString();    // General, and the short dates that follow the computer's language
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

    // Theme colours, in the order styles count them: light 1, dark 1, light 2, dark 2, accents
    QStringList theme;
    if (zip.contains(QStringLiteral("xl/theme/theme1.xml"))) {
        QXmlStreamReader x(zip.read(QStringLiteral("xl/theme/theme1.xml")));
        bool inside = false;
        while (!x.atEnd()) {
            x.readNext();
            if (x.name() == QLatin1String("clrScheme")) { if (x.isEndElement()) break; inside = true; }
            else if (inside && x.isStartElement() && x.name() == QLatin1String("srgbClr")) theme << attr(x, "val");
            else if (inside && x.isStartElement() && x.name() == QLatin1String("sysClr")) theme << attr(x, "lastClr");
        }
        if (theme.size() >= 4) { theme.move(0, 1); theme.move(2, 3); }
    }

    // Styles: which cellXfs indices are date formats, and the look of each
    QVector<bool> dateStyle;
    QVector<CellStyle> looks;
    {
        QVector<CellStyle> fonts;
        QStringList fills;
        QVector<bool> borders;
        QString where;
        QHash<int, QString> customFormats;
        QXmlStreamReader x(zip.read(QStringLiteral("xl/styles.xml")));
        bool inCellXfs = false;
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement()) {
                const QString tag = x.name().toString();
                if (tag == QLatin1String("fonts") || tag == QLatin1String("fills") || tag == QLatin1String("borders") || tag == QLatin1String("dxfs") || tag == QLatin1String("cellStyleXfs")) where = tag;
                else if (where == QLatin1String("fonts")) {
                    const QString val = attr(x, "val");
                    const bool on = val.isEmpty() || (val != QLatin1String("0") && val != QLatin1String("false") && val != QLatin1String("none"));
                    if (tag == QLatin1String("font")) fonts << CellStyle();
                    else if (fonts.isEmpty()) {}
                    else if (tag == QLatin1String("b")) fonts.last().bold = on;
                    else if (tag == QLatin1String("i")) fonts.last().italic = on;
                    else if (tag == QLatin1String("u")) fonts.last().underline = on;
                    else if (tag == QLatin1String("color")) {
                        const QString c = readColor(x, theme);
                        if (c != QLatin1String("#000000")) fonts.last().color = c;
                    }
                } else if (where == QLatin1String("fills")) {
                    if (tag == QLatin1String("fill")) fills << QString();
                    else if (tag == QLatin1String("fgColor") && !fills.isEmpty()) fills.last() = readColor(x, theme);
                } else if (where == QLatin1String("borders")) {
                    if (tag == QLatin1String("border")) borders << false;
                    else if (!borders.isEmpty() && !attr(x, "style").isEmpty() && attr(x, "style") != QLatin1String("none")) borders.last() = true;
                } else if (inCellXfs && tag == QLatin1String("alignment") && !looks.isEmpty()) {
                    const QString h = attr(x, "horizontal"), wrap = attr(x, "wrapText");
                    if (h == QLatin1String("left") || h == QLatin1String("center") || h == QLatin1String("right")) looks.last().align = h;
                    looks.last().wrap = wrap == QLatin1String("1") || wrap == QLatin1String("true");
                }
                if (x.name() == QLatin1String("numFmt")) customFormats.insert(attr(x, "numFmtId").toInt(), attr(x, "formatCode"));
                else if (x.name() == QLatin1String("cellXfs")) { inCellXfs = true; where.clear(); }
                else if (inCellXfs && x.name() == QLatin1String("xf")) {
                    int id = attr(x, "numFmtId").toInt();
                    bool isDate = customFormats.contains(id) ? isDateFormatCode(customFormats.value(id)) : isBuiltinDateFormat(id);
                    dateStyle << isDate;
                    CellStyle look = fonts.value(attr(x, "fontId").toInt());
                    look.background = fills.value(attr(x, "fillId").toInt());
                    look.border = borders.value(attr(x, "borderId").toInt());
                    look.format = customFormats.contains(id) ? customFormats.value(id) : builtinFormat(id);
                    if (look.format.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) look.format.clear();
                    looks << look;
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
        QHash<QString, QPair<CellPos, QString> > sharedFormulas;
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
            if (x.name() == QLatin1String("col")) {
                const int from = attr(x, "min").toInt(), to = qMin(attr(x, "max").toInt(), from + 255);
                const double width = attr(x, "width").toDouble();
                if (width > 0 && attr(x, "hidden") != QLatin1String("1")) for (int c = from; c >= 1 && c <= to; ++c) sheet.columnWidths.insert(c - 1, width * 7 + 5);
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
                QString formula;
                while (!x.atEnd()) {
                    x.readNext();
                    if (x.isStartElement()) {
                        if (x.name() == QLatin1String("v")) raw = x.readElementText();
                        else if (x.name() == QLatin1String("f")) {
                            const QString kind = attr(x, "t"), si = attr(x, "si");
                            formula = FormulaEngine::fromFile(x.readElementText().trimmed());
                            if (kind == QLatin1String("shared")) {
                                if (!formula.isEmpty()) sharedFormulas.insert(si, qMakePair(CellPos(row, col), formula));
                                else if (sharedFormulas.contains(si)) {
                                    const QPair<CellPos, QString> m = sharedFormulas.value(si);
                                    formula = FormulaEngine::shifted(m.second, row - m.first.first, col - m.first.second);
                                }
                            } else if (kind == QLatin1String("dataTable")) formula.clear();
                        }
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
                if (row >= 1048576 || col >= 16384) continue;
                if (!formula.isEmpty()) sheet.formulas.insert(CellPos(row, col), formula);
                const bool empty = !value.isValid() || (value.type() == QVariant::String && value.toString().isEmpty());
                if (style > 0 && style < looks.size()) {
                    const CellStyle &look = looks.at(style);
                    // empty cells keep only what can be seen; whole coloured columns would be endless
                    if (!look.isDefault() && (!empty || !formula.isEmpty() || ((!look.background.isEmpty() || look.border || !look.format.isEmpty()) && sheet.styles.size() < 200000)))
                        sheet.styles.insert(CellPos(row, col), look);
                }
                if (empty) continue;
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

    // Styles beyond the four fixed ones: kind (0 value, 1 date, 2 date and time, 3 header) + look -> index
    QHash<QString, int> styleIndex;
    QStringList xfs, fonts, fills, numFmts;
    auto styleFor = [&](int kind, const CellStyle &look) -> int {
        if (look.isDefault()) return kind;
        const QString key = QString::number(kind) + QLatin1Char('\n') + look.key();
        if (styleIndex.contains(key)) return styleIndex.value(key);
        int font = kind == 3 ? 1 : 0, fill = kind == 3 ? 2 : 0, fmt = kind == 1 ? 14 : kind == 2 ? 164 : 0;
        if (look.bold || look.italic || look.underline || !look.color.isEmpty()) {
            const QString f = QStringLiteral("<font>%1%2%3<sz val=\"11\"/>%4<name val=\"Calibri\"/></font>")
                .arg(look.bold || kind == 3 ? QStringLiteral("<b/>") : QString(), look.italic ? QStringLiteral("<i/>") : QString(), look.underline ? QStringLiteral("<u/>") : QString(),
                     look.color.isEmpty() ? QString() : QStringLiteral("<color rgb=\"FF%1\"/>").arg(QColor(look.color).name().mid(1).toUpper()));
            if (!fonts.contains(f)) fonts << f;
            font = 2 + fonts.indexOf(f);
        }
        if (!look.background.isEmpty()) {
            const QString f = QStringLiteral("<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF%1\"/><bgColor indexed=\"64\"/></patternFill></fill>").arg(QColor(look.background).name().mid(1).toUpper());
            if (!fills.contains(f)) fills << f;
            fill = 3 + fills.indexOf(f);
        }
        if (!look.format.isEmpty()) {
            const QString code = NumberFormat::resolve(look.format);
            if (!numFmts.contains(code)) numFmts << code;
            fmt = 165 + numFmts.indexOf(code);
        }
        QString align;
        if (!look.align.isEmpty()) align += QStringLiteral(" horizontal=\"%1\"").arg(xmlEscape(look.align));
        if (look.wrap) align += QStringLiteral(" wrapText=\"1\"");
        xfs << QStringLiteral("<xf numFmtId=\"%1\" fontId=\"%2\" fillId=\"%3\" borderId=\"%4\" xfId=\"0\" applyNumberFormat=\"1\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\"%5")
                   .arg(fmt).arg(font).arg(fill).arg(look.border ? 1 : 0)
                   .arg(align.isEmpty() ? QStringLiteral("/>") : QStringLiteral(" applyAlignment=\"1\"><alignment%1/></xf>").arg(align));
        styleIndex.insert(key, 3 + xfs.size());
        return 3 + xfs.size();
    };
    bool anyFormula = false;

    QSet<QString> used;
    for (int si = 0; si < sheets.size(); ++si) {
        const SheetData &s = sheets.at(si);
        const int idx = si + 1;
        QString name = safeSheetName(s.name, used);
        contentTypes += QStringLiteral("<Override PartName=\"/xl/worksheets/sheet%1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>").arg(idx);
        wbXml += QStringLiteral("<sheet name=\"%1\" sheetId=\"%2\" r:id=\"rId%2\"/>").arg(xmlEscape(name)).arg(idx);
        wbRels += QStringLiteral("<Relationship Id=\"rId%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet%1.xml\"/>").arg(idx);

        int cols = s.columnCount();
        QMap<int, int> lastStyled;       // row -> last column that has a style or a formula
        for (QHash<CellPos, CellStyle>::const_iterator it = s.styles.constBegin(); it != s.styles.constEnd(); ++it)
            if (!it.value().isDefault()) lastStyled[it.key().first] = qMax(lastStyled.value(it.key().first, 0), it.key().second);
        for (QHash<CellPos, QString>::const_iterator it = s.formulas.constBegin(); it != s.formulas.constEnd(); ++it)
            lastStyled[it.key().first] = qMax(lastStyled.value(it.key().first, 0), it.key().second);
        foreach (int c, lastStyled) cols = qMax(cols, c + 1);
        const int rowCount = qMax(s.rows.size(), lastStyled.isEmpty() ? 0 : lastStyled.lastKey() + 1);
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
            for (int c = 0; c < cols; ++c) x += QStringLiteral("<col min=\"%1\" max=\"%1\" width=\"%2\" customWidth=\"1\"/>").arg(c + 1).arg(s.columnWidths.contains(c) ? QString::number(qBound(0.5, (s.columnWidths.value(c) - 5) / 7, 255.0), 'f', 2) : QString::number(widths.at(c)));
            x += QStringLiteral("</cols>");
        }
        x += QStringLiteral("<sheetData>");
        for (int r = 0; r < rowCount; ++r) {
            const QVariantList row = s.rows.value(r);
            const int cells = qMax(row.size(), lastStyled.value(r, -1) + 1);
            x += QStringLiteral("<row r=\"%1\">").arg(r + 1);
            const bool header = boldHeader && r == 0;
            for (int c = 0; c < cells; ++c) {
                const QVariant v = row.value(c);
                const CellStyle look = s.styles.isEmpty() ? CellStyle() : s.styles.value(CellPos(r, c));
                const QString formula = s.formulas.isEmpty() ? QString() : s.formulas.value(CellPos(r, c));
                const bool empty = v.isNull() || !v.isValid();
                if (empty && formula.isEmpty() && look.isDefault()) continue;
                QString ref = columnName(c) + QString::number(r + 1);
                const int kind = v.type() == QVariant::Date ? 1 : v.type() == QVariant::DateTime ? 2 : header ? 3 : 0;
                const int index = styleFor(kind, look);
                QString style = index ? QStringLiteral(" s=\"%1\"").arg(index) : QString();
                if (!formula.isEmpty()) {
                    anyFormula = true;
                    QString type, val;
                    if (v.type() == QVariant::Bool) { type = QStringLiteral(" t=\"b\""); val = v.toBool() ? QStringLiteral("1") : QStringLiteral("0"); }
                    else if (FormulaEngine::isError(v)) { type = QStringLiteral(" t=\"e\""); val = v.toString() == QLatin1String("#CYCLE!") ? QStringLiteral("#REF!") : v.toString(); }
                    else if (v.type() == QVariant::Date) val = QString::number(toSerial(QDateTime(v.toDate(), QTime(0, 0))), 'g', 15);
                    else if (v.type() == QVariant::DateTime) val = QString::number(toSerial(v.toDateTime()), 'g', 15);
                    else if (v.type() == QVariant::String) { type = QStringLiteral(" t=\"str\""); val = xmlEscape(v.toString()); }
                    else if (!empty) val = QString::number(v.toDouble(), 'g', 15);
                    x += QStringLiteral("<c r=\"") + ref + QLatin1Char('"') + type + style + QStringLiteral("><f>") + xmlEscape(FormulaEngine::toFile(formula)) + QStringLiteral("</f>")
                         + (empty ? QString() : QStringLiteral("<v>") + val + QStringLiteral("</v>")) + QStringLiteral("</c>");
                    continue;
                }
                if (empty) { x += QStringLiteral("<c r=\"%1\"%2/>").arg(ref, style); continue; }
                switch (int(v.type())) {
                case QVariant::Int: case QVariant::UInt: case QVariant::LongLong: case QVariant::ULongLong: case QVariant::Double:
                    x += QStringLiteral("<c r=\"%1\"%2><v>%3</v></c>").arg(ref, style, QString::number(v.toDouble(), 'g', 15));
                    break;
                case QVariant::Bool:
                    x += QStringLiteral("<c r=\"%1\" t=\"b\"%2><v>%3</v></c>").arg(ref, style, v.toBool() ? "1" : "0");
                    break;
                case QVariant::Date:
                    x += QStringLiteral("<c r=\"%1\"%2><v>%3</v></c>").arg(ref, style, QString::number(toSerial(QDateTime(v.toDate(), QTime(0, 0))), 'g', 15));
                    break;
                case QVariant::DateTime:
                    x += QStringLiteral("<c r=\"%1\"%2><v>%3</v></c>").arg(ref, style, QString::number(toSerial(v.toDateTime()), 'g', 15));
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
    wbXml += QStringLiteral("</sheets>") + (anyFormula ? QStringLiteral("<calcPr calcId=\"191029\" fullCalcOnLoad=\"1\"/>") : QString()) + QStringLiteral("</workbook>");
    wbRels += QStringLiteral("<Relationship Id=\"rIdStyles\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/></Relationships>");

    QString formats;
    for (int i = 0; i < numFmts.size(); ++i) formats += QStringLiteral("<numFmt numFmtId=\"%1\" formatCode=\"%2\"/>").arg(165 + i).arg(xmlEscape(numFmts.at(i)));
    const QString styles = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<numFmts count=\"") + QString::number(1 + numFmts.size()) + QStringLiteral("\"><numFmt numFmtId=\"164\" formatCode=\"yyyy-mm-dd hh:mm:ss\"/>") + formats + QStringLiteral("</numFmts>"
        "<fonts count=\"") + QString::number(2 + fonts.size()) + QStringLiteral("\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font><font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font>") + fonts.join(QString()) + QStringLiteral("</fonts>"
        "<fills count=\"") + QString::number(3 + fills.size()) + QStringLiteral("\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>"
        "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFDDEBF7\"/><bgColor indexed=\"64\"/></patternFill></fill>") + fills.join(QString()) + QStringLiteral("</fills>"
        "<borders count=\"2\"><border><left/><right/><top/><bottom/><diagonal/></border>"
        "<border><left style=\"thin\"/><right style=\"thin\"/><top style=\"thin\"/><bottom style=\"thin\"/><diagonal/></border></borders>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
        "<cellXfs count=\"") + QString::number(4 + xfs.size()) + QStringLiteral("\">"
        "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
        "<xf numFmtId=\"14\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>"
        "<xf numFmtId=\"164\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>"
        "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"2\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\"/>") + xfs.join(QString()) + QStringLiteral("</cellXfs>"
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
