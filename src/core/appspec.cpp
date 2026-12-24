#include "appspec.h"
#include "aiassistant.h"
#include "compat.h"
#include "database.h"
#include "widgetregistry.h"

#include <QHash>
#include <QJSEngine>
#include <QJSValue>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QtGlobal>

namespace AppSpec {

namespace {

const int kMargin = 24;
const int kGap = 12;

QString norm(const QString &s)
{
    QString o;
    o.reserve(s.size());
    foreach (const QChar c, s) if (c.isLetterOrNumber()) o += c.toLower();
    return o;
}

QString singular(const QString &n)
{
    if (n.size() > 4 && n.endsWith(QLatin1String("ies"))) return n.left(n.size() - 3) + QLatin1Char('y');
    if (n.size() > 4 && (n.endsWith(QLatin1String("ses")) || n.endsWith(QLatin1String("xes")) || n.endsWith(QLatin1String("ches"))))
        return n.left(n.size() - 2);
    if (n.size() > 3 && n.endsWith(QLatin1Char('s')) && !n.endsWith(QLatin1String("ss"))) return n.left(n.size() - 1);
    return n;
}

QString str(const QJsonObject &o, const char *key)
{
    QJsonValue v = o.value(QLatin1String(key));
    if (v.isString()) return v.toString().trimmed();
    if (v.isDouble()) return QString::number(v.toDouble());
    if (v.isBool()) return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    return QString();
}

QStringList strList(const QJsonValue &v)
{
    QStringList out;
    if (v.isArray()) {
        foreach (const QJsonValue &x, v.toArray()) {
            QString s = x.isString() ? x.toString().trimmed() : (x.isDouble() ? QString::number(x.toDouble()) : QString());
            if (!s.isEmpty()) out << s;
        }
    } else if (v.isString()) {
        foreach (const QString &s, v.toString().split(QRegularExpression(QStringLiteral("\\s*[,;]\\s*|\\s+and\\s+")), SGAB_SKIP_EMPTY))
            out << s.trimmed();
    }
    return out;
}

QString pretty(const QString &column)
{
    QString s = column;
    s.replace(QLatin1Char('_'), QLatin1Char(' '));
    s.replace(QRegularExpression(QStringLiteral("([a-z])([A-Z])")), QStringLiteral("\\1 \\2"));
    s = s.simplified();
    if (!s.isEmpty()) s[0] = s.at(0).toUpper();
    return s;
}

QString jsStr(const QString &s)
{
    QString o = QStringLiteral("\"");
    foreach (const QChar c, s) {
        switch (c.unicode()) {
        case '\\': o += QLatin1String("\\\\"); break;
        case '"': o += QLatin1String("\\\""); break;
        case '\n': o += QLatin1String("\\n"); break;
        case '\r': break;
        case '\t': o += QLatin1String("\\t"); break;
        default: o += c;
        }
    }
    return o + QLatin1Char('"');
}

QString q(const QString &ident) { return Database::quoteIdent(ident); }

bool validName(const QString &n)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z][A-Za-z0-9_]{0,59}$"));
    return re.match(n).hasMatch();
}

bool isNumericType(const QString &t)
{
    const QString u = t.toUpper();
    return u.contains(QLatin1String("INT")) || u.contains(QLatin1String("REAL")) || u.contains(QLatin1String("NUM")) ||
           u.contains(QLatin1String("DOUB")) || u.contains(QLatin1String("FLOAT")) || u.contains(QLatin1String("DEC"));
}

QString prefixFor(const QString &type)
{
    static const char *p[][2] = {
        {"Label", "lbl"}, {"Button", "btn"}, {"LineEdit", "txt"}, {"TextEdit", "memo"}, {"SpinBox", "spn"},
        {"DoubleSpinBox", "num"}, {"CheckBox", "chk"}, {"RadioButton", "opt"}, {"ComboBox", "cbo"}, {"ListBox", "lst"},
        {"DateEdit", "dte"}, {"Calendar", "cal"}, {"Slider", "sld"}, {"ProgressBar", "prg"}, {"GroupBox", "grp"},
        {"Panel", "pnl"}, {"Line", "line"}, {"Image", "img"}, {"DataGrid", "grid"}, {"TableManager", "tables"}, {"RecordNavigator", "nav"},
        {"Chart", "chart"}, {"KpiCard", "kpi"}, {"SearchBox", "search"}, {"ExcelImport", "btnImport"},
        {"ExcelExport", "btnExport"}, {"ReportButton", "btnReport"}, {"ReportView", "report"}, {"Console", "console"},
        {"Timer", "timer"}, {"Spreadsheet", "sheet"}, {"PivotTable", "pivot"}, {"TreeView", "tree"}, {"Gauge", "gauge"},
        {"LcdNumber", "lcd"}, {"Dial", "dial"}, {"TimeEdit", "tme"}, {"DateTimeEdit", "dtm"}, {"ToggleSwitch", "tgl"},
        {"FilePicker", "file"}, {"Hyperlink", "link"}, {"AiAssistant", "aiAssistant"},
        {"Tags", "tags"}, {"Badge", "badge"}, {"Avatar", "av"}, {"Icon", "ico"}, {"Alert", "alert"}, {"ProgressRing", "ring"},
        {"Spinner", "busy"}, {"Timeline", "tl"}, {"Card", "card"}, {"AppBar", "bar"}, {"TabBar", "tab"}, {"Steps", "steps"},
        {"Breadcrumb", "crumb"}, {"Accordion", "acc"}, {"Rating", "rate"}, {"ColorPicker", "clr"}, {"CardList", "list"}, {"QrCode", "qrc"}, {"QrScanner", "scan"},
        {"LoginPanel", "loginPanel"}, {"UserManager", "userManager"}, {"UserMenu", "userMenu"}, {0, 0}};
    for (int i = 0; p[i][0]; ++i) if (type == QLatin1String(p[i][0])) return QLatin1String(p[i][1]);
    return QStringLiteral("w");
}

// Unique widget / function names across the whole project.
class Names {
public:
    void use(const QString &n) { m_used.insert(n.toLower()); }
    bool used(const QString &n) const { return m_used.contains(n.toLower()); }
    QString take(const QString &wanted)
    {
        QString base = wanted;
        if (base.isEmpty() || !(base.at(0).isLetter() || base.at(0) == QLatin1Char('_'))) base = QStringLiteral("w") + base;
        QString n = base;
        for (int i = 2; used(n); ++i) n = base + QString::number(i);
        use(n);
        return n;
    }

private:
    QSet<QString> m_used;
};

// Tables and columns of the database, with spelling-tolerant lookup.
struct Data {
    Database *db = 0;
    QStringList tables;
    QHash<QString, QList<ColumnDef> > columns;   // lower-case table -> columns (internal _ columns kept)

    void load(Database *d)
    {
        db = d;
        if (!db || !db->isOpen()) return;
        tables = db->tables();
        foreach (const QString &t, tables) columns.insert(t.toLower(), db->columns(t));
    }
    QString table(const QString &typed) const
    {
        if (typed.isEmpty()) return QString();
        return closestName(typed, tables);
    }
    QStringList columnNames(const QString &table) const
    {
        QStringList out;
        foreach (const ColumnDef &c, columns.value(table.toLower())) if (!c.name.startsWith(QLatin1Char('_'))) out << c.name;
        return out;
    }
    bool hasColumn(const QString &table, const QString &col) const
    {
        foreach (const ColumnDef &c, columns.value(table.toLower())) if (c.name.compare(col, Qt::CaseInsensitive) == 0) return true;
        return false;
    }
    QString column(const QString &table, const QString &typed) const
    {
        if (typed.isEmpty()) return QString();
        return closestName(typed, columnNames(table));
    }
    QString type(const QString &table, const QString &col) const
    {
        foreach (const ColumnDef &c, columns.value(table.toLower())) if (c.name == col) return c.type.toUpper();
        return QString();
    }
    int distinct(const QString &table, const QString &col) const
    {
        if (!db) return -1;
        QVariant v = db->scalar(QStringLiteral("SELECT COUNT(DISTINCT %1) FROM %2").arg(q(col), q(table)));
        return v.isValid() ? v.toInt() : -1;
    }
    bool validWhere(const QString &table, const QString &where) const
    {
        if (!db || where.contains(QLatin1Char(';'))) return false;
        QueryResult r = db->query(QStringLiteral("SELECT 1 FROM %1 WHERE %2 LIMIT 0").arg(q(table), where));
        return r.ok();
    }
    bool validSelect(const QString &sql) const
    {
        if (!db || !Database::isReadOnlySql(sql)) return false;
        QString s = sql.trimmed();
        while (s.endsWith(QLatin1Char(';'))) s.chop(1);
        if (s.contains(QLatin1Char(';'))) return false;
        return db->query(QStringLiteral("SELECT * FROM (%1) LIMIT 0").arg(s)).ok();
    }
};

enum Group { GFull, GHalf, GFields, GInline, GFixed };

struct Block {
    Group group = GFull;
    QString inlineKey;           // inline blocks with the same key share rows
    QList<WidgetItem> widgets;   // geometry relative to the block
    int w = 0, h = 0;
    int stretch = -1;            // index of the widget that takes the full/half width
    // field rows
    bool tall = false;
};

struct QueryTpl {                // a query-bound widget the filters must update
    QString widget, table, head, tail, baseWhere;
};

struct FieldInfo {
    QString widget, column, caption, type;
    bool required = false;
};

class Compiler {
public:
    Compiler(const QJsonObject &spec, Database *db, const Project &project, const QString &replacing)
        : m_in(spec), m_project(project), m_replacing(replacing)
    {
        m_data.load(db);
    }
    Compiled run();

private:
    void note(const QString &s) { if (!m_out.fixes.contains(s)) m_out.fixes << s; }
    QString kindOf(const QJsonObject &it, QString *widgetType);
    QString findTable(const QString &typed, const QString &what);
    QString findColumn(const QString &table, const QString &typed, const QString &what);
    WidgetItem make(const QString &type, const QString &name);
    QString nameFor(const QString &type, const QString &base);
    void addBlock(const Block &b, const QJsonObject &it);
    void addFieldItem(const QJsonObject &it);
    void addCaptioned(const QString &caption, const WidgetItem &w, const QString &key);
    void handler(const QString &widget, const QString &event, const QString &args, const QString &comment, const QString &body);
    QString gridFor(const QString &table) const;
    QString aggSql(const QString &agg, const QString &col) const;
    bool checkJs(const QString &code, QString *error) const;
    void layout();
    void writeCode();
    void finishButtons();

    QJsonObject m_in;
    const Project &m_project;
    QString m_replacing;
    Data m_data;
    Names m_names;
    Compiled m_out;

    QString m_table, m_mode, m_formName;
    QList<Block> m_blocks;
    QList<FieldInfo> m_fields;
    QHash<QString, QString> m_gridByTable;           // lower table -> first grid name
    QStringList m_gridNames;
    QList<QueryTpl> m_queries;
    QList<QPair<QString, QString> > m_filters;       // combo name, column (main table)
    QList<QPair<QString, QString> > m_filterTables;  // combo name, table
    QStringList m_calcs;                             // calc function bodies (statements)
    QSet<QString> m_calcInputs;                      // field widgets that trigger the calcs
    QStringList m_functions;                         // generated JS functions
    QJsonArray m_cleanItems;
    bool m_hasSave = false, m_hasNavigator = false, m_needClear = false;
    QSet<QString> m_handled;                         // widget_event already written
};

QString Compiler::kindOf(const QJsonObject &it, QString *widgetType)
{
    QString k = norm(str(it, "kind"));
    if (k.isEmpty()) k = norm(str(it, "type"));
    if (k == QLatin1String("assistant") || k == QLatin1String("ai") || k == QLatin1String("aiassistant") || k == QLatin1String("chatbot")
        || k == QLatin1String("aichat") || k == QLatin1String("assistent")) {
        *widgetType = QStringLiteral("AiAssistant");
        return QStringLiteral("widget");
    }
    // sign-in widgets ("login screen", "sign in", "user admin", "logout button")
    static const char *security[][2] = {
        {"login", "LoginPanel"}, {"signin", "LoginPanel"}, {"logon", "LoginPanel"}, {"loginform", "LoginPanel"}, {"loginscreen", "LoginPanel"},
        {"loginpanel", "LoginPanel"}, {"loginbox", "LoginPanel"}, {"signinform", "LoginPanel"}, {"loggin", "LoginPanel"}, {"lgin", "LoginPanel"},
        {"tablemanager", "TableManager"}, {"tableadmin", "TableManager"}, {"managetables", "TableManager"}, {"users", "UserManager"}, {"usermanager", "UserManager"}, {"useradmin", "UserManager"}, {"manageusers", "UserManager"}, {"accounts", "UserManager"},
        {"usermenu", "UserMenu"}, {"logout", "UserMenu"}, {"signout", "UserMenu"}, {"logoutbutton", "UserMenu"}, {"account", "UserMenu"},
        {"currentuser", "UserMenu"}, {0, 0}};
    for (int i = 0; security[i][0]; ++i)
        if (k == QLatin1String(security[i][0])) { *widgetType = QLatin1String(security[i][1]); return QStringLiteral("widget"); }
    static const char *alias[][2] = {
        {"heading", "heading"}, {"header", "heading"}, {"title", "heading"}, {"h1", "heading"},
        {"text", "text"}, {"label", "text"}, {"note", "text"}, {"paragraph", "text"}, {"description", "text"}, {"hint", "text"},
        {"field", "field"}, {"input", "field"}, {"textbox", "field"}, {"entry", "field"}, {"box", "field"}, {"inputfield", "field"},
        {"fields", "fields"}, {"form", "fields"}, {"inputs", "fields"},
        {"grid", "grid"}, {"datagrid", "grid"}, {"table", "grid"}, {"list", "grid"}, {"datatable", "grid"}, {"records", "grid"},
        {"search", "search"}, {"searchbox", "search"}, {"find", "search"},
        {"filter", "filter"}, {"filterbox", "filter"}, {"dropdownfilter", "filter"}, {"slicer", "filter"},
        {"chart", "chart"}, {"graph", "chart"}, {"plot", "chart"}, {"barchart", "chart"}, {"piechart", "chart"}, {"linechart", "chart"},
        {"kpi", "kpi"}, {"kpicard", "kpi"}, {"card", "kpi"}, {"total", "kpi"}, {"metric", "kpi"}, {"stat", "kpi"}, {"summary", "kpi"},
        {"gauge", "gauge"}, {"meter", "gauge"},
        {"pivot", "pivot"}, {"pivottable", "pivot"}, {"crosstab", "pivot"},
        {"tree", "tree"}, {"treeview", "tree"}, {"hierarchy", "tree"},
        {"navigator", "navigator"}, {"nav", "navigator"}, {"recordnavigator", "navigator"},
        {"button", "button"}, {"btn", "button"}, {"action", "button"},
        {"calc", "calc"}, {"calculation", "calc"}, {"formula", "calc"}, {"computed", "calc"}, {"calculated", "calc"},
        {"widget", "widget"}, {"control", "widget"}, {"other", "widget"}, {0, 0}};
    for (int i = 0; alias[i][0]; ++i) if (k == QLatin1String(alias[i][0])) return QLatin1String(alias[i][1]);
    // a widget type used as the kind ("Slider", "Calendar")
    foreach (const WidgetType &w, WidgetRegistry::instance().types())
        if (norm(w.id) == k || norm(w.displayName) == k) { *widgetType = w.id; return QStringLiteral("widget"); }
    // close misspellings of the kinds ("buton", "chrat")
    QStringList kinds;
    for (int i = 0; alias[i][0]; ++i) kinds << QLatin1String(alias[i][0]);
    QString c = closestName(k, kinds);
    if (!c.isEmpty()) for (int i = 0; alias[i][0]; ++i) if (c == QLatin1String(alias[i][0])) return QLatin1String(alias[i][1]);
    QString t = widgetTypeFor(str(it, "kind"));
    if (!t.isEmpty()) { *widgetType = t; return QStringLiteral("widget"); }
    return QString();
}

QString Compiler::findTable(const QString &typed, const QString &what)
{
    if (typed.isEmpty()) return m_table;
    QString t = m_data.table(typed);
    if (t.isEmpty()) {
        note(QObject::tr("There is no table called \"%1\", so %2 uses %3.").arg(typed, what, m_table.isEmpty() ? QObject::tr("nothing") : m_table));
        return m_table;
    }
    if (t != typed) note(QObject::tr("Read \"%1\" as the table %2.").arg(typed, t));
    return t;
}

QString Compiler::findColumn(const QString &table, const QString &typed, const QString &what)
{
    if (typed.isEmpty() || table.isEmpty()) return QString();
    QString c = m_data.column(table, typed);
    if (c.isEmpty()) {
        // maybe the column is in another table
        foreach (const QString &t, m_data.tables) {
            if (t == table) continue;
            QString c2 = m_data.column(t, typed);
            if (!c2.isEmpty() && norm(c2) == norm(typed)) {
                note(QObject::tr("\"%1\" is a column of %2, not of %3, so %4 was left out.").arg(typed, t, table, what));
                return QString();
            }
        }
        note(QObject::tr("%1 has no column like \"%2\", so %3 was left out.").arg(table, typed, what));
        return QString();
    }
    if (c != typed && norm(c) != norm(typed)) note(QObject::tr("Read \"%1\" as the column %2.").arg(typed, c));
    return c;
}

WidgetItem Compiler::make(const QString &type, const QString &name)
{
    WidgetItem w;
    w.id = Project::newId();
    w.type = type;
    w.name = name;
    const WidgetType *t = WidgetRegistry::instance().type(type);
    if (t) { w.props = t->defaults(); w.geometry = QRect(QPoint(0, 0), t->defaultSize); }
    return w;
}

QString Compiler::nameFor(const QString &type, const QString &base)
{
    QString b = identifier(base, QString());
    return m_names.take(prefixFor(type) + b);
}

QString Compiler::gridFor(const QString &table) const
{
    return m_gridByTable.value(table.toLower());
}

QString Compiler::aggSql(const QString &agg, const QString &col) const
{
    if (col.isEmpty() || agg == QLatin1String("count")) return QStringLiteral("COUNT(*)");
    QString f = agg == QLatin1String("avg") ? QStringLiteral("AVG") : agg == QLatin1String("min") ? QStringLiteral("MIN")
              : agg == QLatin1String("max") ? QStringLiteral("MAX") : QStringLiteral("SUM");
    return QStringLiteral("%1(%2)").arg(f, q(col));
}

bool Compiler::checkJs(const QString &code, QString *error) const
{
    QJSEngine e;
    QJSValue v = e.evaluate(QStringLiteral("(function () {\n%1\n})").arg(code));
    if (v.isError()) {
        if (error) *error = v.toString();
        return false;
    }
    return true;
}

void Compiler::handler(const QString &widget, const QString &event, const QString &args, const QString &comment, const QString &body)
{
    QString key = (widget + QLatin1Char('_') + event).toLower();
    if (m_handled.contains(key)) return;
    m_handled.insert(key);
    QString f;
    if (!comment.isEmpty()) f += QStringLiteral("// %1\n").arg(comment);
    f += QStringLiteral("function %1_%2(%3) {\n").arg(widget, event, args);
    foreach (const QString &line, body.split(QLatin1Char('\n'))) f += QStringLiteral("    ") + line + QLatin1Char('\n');
    f += QStringLiteral("}\n");
    m_functions << f;
}

static QString agg(const QString &typed, const QString &def)
{
    QString a = norm(typed);
    if (a.isEmpty()) return def;
    if (a.startsWith(QLatin1String("sum")) || a == QLatin1String("total")) return QStringLiteral("sum");
    if (a.startsWith(QLatin1String("av")) || a == QLatin1String("mean")) return QStringLiteral("avg");
    if (a.startsWith(QLatin1String("count")) || a == QLatin1String("number") || a == QLatin1String("how many")) return QStringLiteral("count");
    if (a.startsWith(QLatin1String("min")) || a == QLatin1String("lowest") || a == QLatin1String("smallest")) return QStringLiteral("min");
    if (a.startsWith(QLatin1String("max")) || a == QLatin1String("highest") || a == QLatin1String("largest")) return QStringLiteral("max");
    return def;
}

static QString chartType(const QString &typed)
{
    QString c = norm(typed);
    if (c.isEmpty()) return QStringLiteral("bar");
    if (c.contains(QLatin1String("pie")) || c.contains(QLatin1String("donut")) || c.contains(QLatin1String("circle"))) return QStringLiteral("pie");
    if (c.contains(QLatin1String("hbar")) || c.contains(QLatin1String("horiz"))) return QStringLiteral("hbar");
    if (c.contains(QLatin1String("area"))) return QStringLiteral("area");
    if (c.contains(QLatin1String("line")) || c.contains(QLatin1String("trend"))) return QStringLiteral("line");
    return QStringLiteral("bar");
}

void Compiler::addBlock(const Block &b, const QJsonObject &it)
{
    Block blk = b;
    // fixed position when the item says where it goes (forms described by fromForm())
    if (it.contains(QLatin1String("x")) && it.contains(QLatin1String("y")) && blk.widgets.size() == 1) {
        int x = it.value(QLatin1String("x")).toInt(), y = it.value(QLatin1String("y")).toInt();
        int w = it.value(QLatin1String("w")).toInt(blk.widgets.first().geometry.width());
        int h = it.value(QLatin1String("h")).toInt(blk.widgets.first().geometry.height());
        blk.group = GFixed;
        blk.widgets[0].geometry = QRect(qBound(0, x, 4000), qBound(0, y, 4000), qBound(4, w, 4000), qBound(4, h, 4000));
    }
    m_blocks << blk;
}

void Compiler::addCaptioned(const QString &caption, const WidgetItem &w, const QString &key)
{
    Block b;
    b.group = GInline;
    b.inlineKey = key;
    WidgetItem cap = make(QStringLiteral("Label"), m_names.take(QStringLiteral("lbl") + identifier(caption, QStringLiteral("Caption"))));
    cap.props[QStringLiteral("text")] = caption + QLatin1Char(':');
    int cw = qBound(40, caption.size() * 7 + 16, 160);
    cap.geometry = QRect(0, 4, cw, 22);
    WidgetItem in = w;
    in.geometry.moveTo(cw + 4, 0);
    b.widgets << cap << in;
    b.w = in.geometry.right() + 1;
    b.h = qMax(28, in.geometry.height());
    m_blocks << b;
}

void Compiler::addFieldItem(const QJsonObject &it)
{
    QString table = m_table;
    if (!str(it, "table").isEmpty() && m_data.table(str(it, "table")) != m_table) {
        note(QObject::tr("The boxes of one form all go into the main table %1.").arg(m_table));
    }
    QString typed = str(it, "column");
    if (typed.isEmpty()) typed = str(it, "name");
    if (typed.isEmpty()) typed = str(it, "label");
    QString col = findColumn(table, typed, QObject::tr("the box \"%1\"").arg(typed));
    if (col.isEmpty()) return;
    foreach (const FieldInfo &f, m_fields) if (f.column == col) { note(QObject::tr("%1 was asked for twice; it is shown once.").arg(col)); return; }
    QString colType = m_data.type(table, col);
    QString lc = col.toLower();
    QString type = widgetTypeFor(str(it, "widget"));
    static const QStringList inputs = QStringList() << "LineEdit" << "TextEdit" << "SpinBox" << "DoubleSpinBox" << "CheckBox" << "ComboBox"
                                                    << "DateEdit" << "TimeEdit" << "DateTimeEdit" << "ToggleSwitch" << "Slider" << "Dial";
    if (!type.isEmpty() && !inputs.contains(type)) type.clear();
    if (m_mode == QLatin1String("view")) type = QStringLiteral("Label");
    if (type.isEmpty()) {
        QRegularExpression boolName(QStringLiteral("^(is|has|active|enabled|done|paid|closed|approved|completed|vip|flag)|(_flag|active|paid)$"));
        QRegularExpression longText(QStringLiteral("note|comment|descr|remark|address|detail|memo"));
        if (colType.contains(QLatin1String("DATETIME"))) type = QStringLiteral("DateTimeEdit");
        else if (colType.contains(QLatin1String("DATE"))) type = QStringLiteral("DateEdit");
        else if (colType.contains(QLatin1String("INT")) && boolName.match(lc).hasMatch()) type = QStringLiteral("CheckBox");
        else if (colType.contains(QLatin1String("INT"))) type = QStringLiteral("SpinBox");
        else if (isNumericType(colType)) type = QStringLiteral("DoubleSpinBox");
        else if (longText.match(lc).hasMatch()) type = QStringLiteral("TextEdit");
        else {
            int d = m_data.distinct(table, col);
            qint64 rows = m_data.db ? m_data.db->rowCount(table) : 0;
            type = (d > 0 && d <= 15 && rows >= d * 2) ? QStringLiteral("ComboBox") : QStringLiteral("LineEdit");
        }
    }
    QString caption = str(it, "label");
    if (caption.isEmpty() || norm(caption) == norm(typed)) caption = pretty(col);
    WidgetItem w = make(type, nameFor(type, col));
    w.geometry.setSize(QSize(260, type == QLatin1String("TextEdit") ? 64 : 28));
    if (type == QLatin1String("CheckBox") || type == QLatin1String("ToggleSwitch")) w.props[QStringLiteral("text")] = QString();
    if (type == QLatin1String("SpinBox")) { w.props[QStringLiteral("minimum")] = -1000000000; w.props[QStringLiteral("maximum")] = 1000000000; }
    if (type == QLatin1String("ComboBox")) {
        w.props[QStringLiteral("editable")] = true;
        w.props[QStringLiteral("itemsTable")] = table;
        w.props[QStringLiteral("itemsColumn")] = col;
    }
    if (type == QLatin1String("LineEdit") && !str(it, "placeholder").isEmpty()) w.props[QStringLiteral("placeholder")] = str(it, "placeholder");
    if (m_mode != QLatin1String("add")) {
        w.props[QStringLiteral("bindTable")] = table;
        w.props[QStringLiteral("bindColumn")] = col;
    }
    if (m_mode == QLatin1String("view")) { w.props[QStringLiteral("bold")] = true; w.props[QStringLiteral("text")] = QString(); }
    FieldInfo fi;
    fi.widget = w.name;
    fi.column = col;
    fi.caption = caption;
    fi.type = type;
    fi.required = it.value(QLatin1String("required")).toBool();
    m_fields << fi;

    Block b;
    b.group = GFields;
    b.tall = type == QLatin1String("TextEdit");
    WidgetItem cap = make(QStringLiteral("Label"), m_names.take(QStringLiteral("lbl") + identifier(col, QStringLiteral("Field"))));
    cap.props[QStringLiteral("text")] = caption + (fi.required ? QStringLiteral(" *") : QString());
    b.widgets << cap << w;
    m_blocks << b;
    QJsonObject clean = it;
    clean[QStringLiteral("kind")] = QStringLiteral("field");
    clean[QStringLiteral("column")] = col;
    clean[QStringLiteral("widget")] = type;
    m_cleanItems << clean;
}

Compiled Compiler::run()
{
    // ---- names already taken by the rest of the project
    foreach (const FormModel &f, m_project.forms) {
        if (f.name.compare(m_replacing, Qt::CaseInsensitive) == 0) continue;
        m_names.use(f.name);
        foreach (const WidgetItem &w, f.widgets) m_names.use(w.name);
    }
    static const char *reserved[] = {"app", "db", "excel", "analysis", "report", "auth", "qr", "print", "Math", "String", "Number", "Date", "Array", "Object",
                                     "JSON", "function", "var", "new", "this", "true", "false", "null", "undefined", "MsgBox", "Worksheets", "Range",
                                     "Cells", "ActiveSheet", "Application", "Console", "System", 0};
    for (int i = 0; reserved[i]; ++i) m_names.use(QLatin1String(reserved[i]));

    if (m_data.tables.isEmpty())
        note(QObject::tr("The project has no data yet (import an Excel file first), so nothing is connected to data."));

    // ---- title, form name, main table, mode
    QString title = str(m_in, "title");
    if (title.isEmpty()) title = QObject::tr("My form");
    m_table = m_data.table(str(m_in, "table"));
    if (!str(m_in, "table").isEmpty() && m_table.isEmpty())
        note(QObject::tr("There is no table called \"%1\".").arg(str(m_in, "table")));
    QJsonArray items = m_in.value(QLatin1String("items")).toArray();
    if (m_table.isEmpty()) {
        // the table that holds most of the columns the items talk about
        int best = 0;
        foreach (const QString &t, m_data.tables) {
            int score = 0;
            foreach (const QJsonValue &v, items) {
                QJsonObject it = v.toObject();
                if (!str(it, "table").isEmpty() && m_data.table(str(it, "table")) == t) score += 3;
                QStringList cols = strList(it.value(QLatin1String("columns")));
                cols << str(it, "column") << str(it, "labelColumn") << str(it, "valueColumn");
                foreach (const QString &c, cols) if (!c.isEmpty() && !m_data.column(t, c).isEmpty()) ++score;
            }
            if (score > best) { best = score; m_table = t; }
        }
        if (m_table.isEmpty() && !m_data.tables.isEmpty()) m_table = m_data.tables.first();
    }
    m_mode = norm(str(m_in, "mode"));
    if (m_mode.startsWith(QLatin1String("add")) || m_mode.startsWith(QLatin1String("new")) || m_mode.startsWith(QLatin1String("enter")) ||
        m_mode.startsWith(QLatin1String("insert")) || m_mode.startsWith(QLatin1String("create")) || m_mode.startsWith(QLatin1String("entry")))
        m_mode = QStringLiteral("add");
    else if (m_mode.startsWith(QLatin1String("view")) || m_mode.startsWith(QLatin1String("read")) || m_mode.startsWith(QLatin1String("show")))
        m_mode = QStringLiteral("view");
    else if (m_mode.startsWith(QLatin1String("edit")) || m_mode.startsWith(QLatin1String("manage")) || m_mode.startsWith(QLatin1String("update")))
        m_mode = QStringLiteral("edit");
    else {
        m_mode = QStringLiteral("edit");
        foreach (const QJsonValue &v, items) {
            QJsonObject it = v.toObject();
            QString dummy;
            if (kindOf(it, &dummy) == QLatin1String("button") && norm(str(it, "action")).startsWith(QLatin1String("save")))
                m_mode = QStringLiteral("add");
        }
    }
    QString wantedName = str(m_in, "formName");
    if (wantedName.isEmpty()) wantedName = title;
    m_formName = identifier(wantedName, QStringLiteral("Form"));
    if (m_names.used(m_formName)) {
        QString base = m_formName;
        for (int i = 2; m_names.used(m_formName); ++i) m_formName = base + QString::number(i);
    }
    m_names.use(m_formName);

    // ---- expand "fields" items, then build every item
    QJsonArray expanded;
    foreach (const QJsonValue &v, items) {
        QJsonObject it = v.toObject();
        QString wt;
        if (kindOf(it, &wt) == QLatin1String("fields")) {
            QStringList cols = strList(it.value(QLatin1String("columns")));
            if (cols.isEmpty() || (cols.size() == 1 && norm(cols.first()) == QLatin1String("all")))
                cols = m_data.columnNames(m_table).mid(0, 12);
            foreach (const QString &c, cols) {
                QJsonObject f;
                f[QStringLiteral("kind")] = QStringLiteral("field");
                f[QStringLiteral("column")] = c;
                expanded << f;
            }
        } else {
            expanded << it;
        }
    }
    if (expanded.size() > 80) { note(QObject::tr("Only the first 80 parts were built.")); while (expanded.size() > 80) expanded.removeLast(); }

    // grids first, so searches, filters and delete buttons know their targets
    foreach (const QJsonValue &v, expanded) {
        QJsonObject it = v.toObject();
        QString wt;
        if (kindOf(it, &wt) != QLatin1String("grid")) continue;
        QString t = str(it, "table").isEmpty() ? m_table : m_data.table(str(it, "table"));
        if (t.isEmpty()) continue;
        QString want = str(it, "name");
        QString n = validName(want) ? m_names.take(want) : nameFor(QStringLiteral("DataGrid"), t);
        m_gridNames << n;
        if (!m_gridByTable.contains(t.toLower())) m_gridByTable.insert(t.toLower(), n);
    }
    int gridIndex = 0;

    for (int idx = 0; idx < expanded.size(); ++idx) {
        QJsonObject it = expanded.at(idx).toObject();
        QString wtype;
        const QString kind = kindOf(it, &wtype);
        QJsonObject clean = it;
        clean[QStringLiteral("kind")] = kind;
        if (kind.isEmpty()) {
            note(QObject::tr("Left out a part of unknown kind \"%1\".").arg(str(it, "kind")));
            continue;
        }
        if (kind == QLatin1String("heading") || kind == QLatin1String("text")) {
            QString text = str(it, "text");
            if (text.isEmpty()) text = str(it, "title");
            if (text.isEmpty()) text = str(it, "label");
            if (text.isEmpty()) continue;
            bool head = kind == QLatin1String("heading");
            WidgetItem w = make(QStringLiteral("Label"), nameFor(QStringLiteral("Label"), head ? QStringLiteral("Title") : QStringLiteral("Note")));
            w.props[QStringLiteral("text")] = text;
            if (head) { w.props[QStringLiteral("fontSize")] = 16; w.props[QStringLiteral("bold")] = true; w.props[QStringLiteral("textColor")] = QStringLiteral("#1F2D3D"); }
            else { w.props[QStringLiteral("wordWrap")] = true; w.props[QStringLiteral("textColor")] = QStringLiteral("#555555"); }
            w.geometry = QRect(0, 0, 400, head ? 34 : qBound(24, 22 * (1 + text.size() / 110), 90));
            Block b;
            b.group = GFull;
            b.widgets << w;
            b.stretch = 0;
            b.h = w.geometry.height();
            addBlock(b, it);
            m_cleanItems << clean;
            continue;
        }
        if (kind == QLatin1String("field")) { addFieldItem(it); continue; }
        if (kind == QLatin1String("grid")) {
            QString t = str(it, "table").isEmpty() ? m_table : findTable(str(it, "table"), QObject::tr("the table view"));
            if (t.isEmpty()) { note(QObject::tr("Left out a table view: there is no data to show.")); continue; }
            QString n = m_gridNames.value(gridIndex++);
            if (n.isEmpty()) n = nameFor(QStringLiteral("DataGrid"), t);
            WidgetItem w = make(QStringLiteral("DataGrid"), n);
            QStringList cols;
            foreach (const QString &c, strList(it.value(QLatin1String("columns")))) {
                QString cc = findColumn(t, c, QObject::tr("the column \"%1\" of the table view").arg(c));
                if (!cc.isEmpty() && !cols.contains(cc)) cols << cc;
            }
            bool editable = it.contains(QLatin1String("editable")) ? it.value(QLatin1String("editable")).toBool() : m_mode == QLatin1String("edit");
            if (!cols.isEmpty() && cols.size() < m_data.columnNames(t).size()) {
                QStringList sel;
                if (m_data.hasColumn(t, QStringLiteral("_id"))) sel << q(QStringLiteral("_id"));
                foreach (const QString &c, cols) sel << q(c);
                w.props[QStringLiteral("bindQuery")] = QStringLiteral("SELECT %1 FROM %2").arg(sel.join(QStringLiteral(", ")), q(t));
                editable = false;
                clean[QStringLiteral("columns")] = QJsonArray::fromStringList(cols);
            } else {
                w.props[QStringLiteral("bindTable")] = t;
                clean.remove(QStringLiteral("columns"));
            }
            QString filter = str(it, "filter");
            if (!filter.isEmpty()) {
                if (m_data.validWhere(t, filter)) w.props[QStringLiteral("filter")] = filter;
                else { note(QObject::tr("The table view's condition \"%1\" does not work on %2 and was left out.").arg(filter, t)); clean.remove(QStringLiteral("filter")); }
            }
            w.props[QStringLiteral("editable")] = editable;
            w.geometry.setSize(QSize(400, qBound(120, it.value(QLatin1String("h")).toInt(240), 600)));
            Block b;
            b.group = norm(str(it, "size")) == QLatin1String("half") ? GHalf : GFull;
            b.widgets << w;
            b.stretch = 0;
            b.h = w.geometry.height();
            addBlock(b, it);
            clean[QStringLiteral("table")] = t;
            clean[QStringLiteral("name")] = n;
            m_cleanItems << clean;
            m_out.summary << QObject::tr("A table showing the %1 records%2.").arg(t, editable ? QObject::tr(" (you can edit them in place)") : QString());
            continue;
        }
        if (kind == QLatin1String("search")) {
            QString target = str(it, "target");
            QString g;
            if (!target.isEmpty()) g = closestName(target, m_gridNames);
            QString t = str(it, "table").isEmpty() ? m_table : m_data.table(str(it, "table"));
            if (g.isEmpty()) g = gridFor(t);
            if (g.isEmpty() && !m_gridNames.isEmpty()) g = m_gridNames.first();
            if (g.isEmpty()) { note(QObject::tr("Left out the search box: it needs a table view to search in.")); continue; }
            WidgetItem w = make(QStringLiteral("SearchBox"), nameFor(QStringLiteral("SearchBox"), QStringLiteral("Search")));
            w.props[QStringLiteral("targetGrid")] = g;
            QString gridTable;
            for (QHash<QString, QString>::const_iterator i = m_gridByTable.constBegin(); i != m_gridByTable.constEnd(); ++i)
                if (i.value() == g) gridTable = i.key();
            QStringList cols;
            foreach (const QString &c, strList(it.value(QLatin1String("columns")))) {
                QString cc = m_data.column(gridTable.isEmpty() ? t : gridTable, c);
                if (!cc.isEmpty()) cols << cc;
            }
            if (!cols.isEmpty()) w.props[QStringLiteral("searchColumns")] = cols.join(QStringLiteral(", "));
            QString ph = str(it, "text");
            w.props[QStringLiteral("placeholder")] = ph.isEmpty() ? QObject::tr("Search...") : ph;
            w.geometry.setSize(QSize(240, 28));
            Block b;
            b.group = GInline;
            b.inlineKey = QStringLiteral("tools");
            b.widgets << w;
            b.w = 240;
            b.h = 28;
            addBlock(b, it);
            clean[QStringLiteral("target")] = g;
            m_cleanItems << clean;
            m_out.summary << QObject::tr("A search box: typing in it shows only the matching rows%1.")
                                 .arg(cols.isEmpty() ? QString() : QObject::tr(" (looks in %1)").arg(cols.join(QStringLiteral(", "))));
            continue;
        }
        if (kind == QLatin1String("filter")) {
            QString t = str(it, "table").isEmpty() ? m_table : findTable(str(it, "table"), QObject::tr("the filter"));
            QString typed = str(it, "column");
            if (typed.isEmpty()) typed = str(it, "label");
            QString col = findColumn(t, typed, QObject::tr("the filter \"%1\"").arg(typed));
            if (col.isEmpty()) continue;
            WidgetItem w = make(QStringLiteral("ComboBox"), nameFor(QStringLiteral("ComboBox"), col));
            w.props[QStringLiteral("itemsTable")] = t;
            w.props[QStringLiteral("itemsColumn")] = col;
            w.props[QStringLiteral("addAllItem")] = true;
            w.geometry.setSize(QSize(170, 28));
            QString caption = str(it, "label");
            if (caption.isEmpty()) caption = pretty(col);
            addCaptioned(caption, w, QStringLiteral("tools"));
            m_filters << qMakePair(w.name, col);
            m_filterTables << qMakePair(w.name, t);
            clean[QStringLiteral("column")] = col;
            clean[QStringLiteral("table")] = t;
            m_cleanItems << clean;
            m_out.summary << QObject::tr("A %1 list: choosing a value shows only those rows (and updates the totals and charts of %2).").arg(caption, t);
            continue;
        }
        if (kind == QLatin1String("chart")) {
            QString t = str(it, "table").isEmpty() ? m_table : findTable(str(it, "table"), QObject::tr("the chart"));
            QString lt = str(it, "labelColumn");
            if (lt.isEmpty()) lt = str(it, "column");
            QString label = findColumn(t, lt, QObject::tr("the chart"));
            if (label.isEmpty() && lt.isEmpty()) {
                // no group column given: "Amount by Region" in the title, a filter's column, or a short text column
                QRegularExpressionMatch bm = QRegularExpression(QStringLiteral("\\b(?:by|per)\\s+([\\w ]+)$"), QRegularExpression::CaseInsensitiveOption).match(str(it, "title"));
                if (bm.hasMatch()) label = m_data.column(t, bm.captured(1).trimmed());
                for (int k = 0; label.isEmpty() && k < items.size(); ++k) {
                    QJsonObject o = items.at(k).toObject();
                    QString wt2;
                    if (kindOf(o, &wt2) == QLatin1String("filter")) label = m_data.column(t, str(o, "column"));
                }
                int bestD = 1000000;
                if (label.isEmpty()) {
                    foreach (const QString &c, m_data.columnNames(t)) {
                        const QString ty = m_data.type(t, c);
                        if (isNumericType(ty) || ty.contains(QLatin1String("DATE"))) continue;
                        int d = m_data.distinct(t, c);
                        if (d >= 2 && d <= 50 && d < bestD) { bestD = d; label = c; }
                    }
                }
                if (label.isEmpty()) { note(QObject::tr("Left out a chart: it needs a column to group by (for example Region).")); continue; }
                note(QObject::tr("The chart did not say what to group by, so it groups by %1.").arg(label));
            }
            if (label.isEmpty()) continue;
            QString value = str(it, "valueColumn").isEmpty() ? QString() : findColumn(t, str(it, "valueColumn"), QObject::tr("the chart's values"));
            QString a = agg(str(it, "aggregate"), value.isEmpty() ? QStringLiteral("count") : QStringLiteral("sum"));
            if (!value.isEmpty() && (a == QLatin1String("sum") || a == QLatin1String("avg")) && !isNumericType(m_data.type(t, value))) {
                note(QObject::tr("%1 is not a number, so the chart counts rows instead.").arg(value));
                value.clear();
                a = QStringLiteral("count");
            }
            if (value.isEmpty()) a = QStringLiteral("count");
            QString ct = chartType(str(it, "chartType").isEmpty() ? str(it, "type") : str(it, "chartType"));
            QString labelExpr = q(label);
            QString labelText = pretty(label);
            bool byTime = m_data.type(t, label).contains(QLatin1String("DATE"));
            if (byTime) {
                labelExpr = QStringLiteral("substr(%1, 1, 7)").arg(q(label));
                labelText = QObject::tr("Month");
                if (ct == QLatin1String("bar") && str(it, "chartType").isEmpty()) ct = QStringLiteral("line");
            }
            int limit = qBound(1, it.value(QLatin1String("limit")).toInt(byTime ? 36 : 12), 100);
            QString aggLabel = a == QLatin1String("count") ? QObject::tr("Count") : QStringLiteral("%1 %2").arg(a == QLatin1String("avg") ? QObject::tr("Average") : a == QLatin1String("sum") ? QObject::tr("Total") : a == QLatin1String("min") ? QObject::tr("Lowest") : QObject::tr("Highest"), pretty(value));
            QString titleText = str(it, "title");
            if (titleText.isEmpty()) titleText = value.isEmpty() ? QObject::tr("Number of %1 by %2").arg(t, labelText) : QObject::tr("%1 by %2").arg(aggLabel, labelText);
            QueryTpl qt;
            qt.table = t;
            qt.head = QStringLiteral("SELECT %1, %2 FROM %3").arg(labelExpr, aggSql(a, value), q(t));
            qt.tail = QStringLiteral(" GROUP BY 1 ORDER BY %1 LIMIT %2").arg(byTime ? QStringLiteral("1") : QStringLiteral("2 DESC")).arg(limit);
            WidgetItem w = make(QStringLiteral("Chart"), nameFor(QStringLiteral("Chart"), value.isEmpty() ? label : value + QStringLiteral("By") + label));
            w.props[QStringLiteral("chartType")] = ct;
            w.props[QStringLiteral("title")] = titleText;
            w.props[QStringLiteral("bindQuery")] = qt.head + qt.tail;
            w.geometry.setSize(QSize(400, qBound(160, it.value(QLatin1String("h")).toInt(260), 600)));
            qt.widget = w.name;
            m_queries << qt;
            Block b;
            b.group = norm(str(it, "size")) == QLatin1String("full") ? GFull : GHalf;
            b.widgets << w;
            b.stretch = 0;
            b.h = w.geometry.height();
            addBlock(b, it);
            clean[QStringLiteral("table")] = t;
            clean[QStringLiteral("labelColumn")] = label;
            if (value.isEmpty()) clean.remove(QStringLiteral("valueColumn")); else clean[QStringLiteral("valueColumn")] = value;
            clean[QStringLiteral("aggregate")] = a;
            clean[QStringLiteral("chartType")] = ct;
            clean[QStringLiteral("title")] = titleText;
            m_cleanItems << clean;
            m_out.summary << QObject::tr("A %1 chart \"%2\" from %3 that updates by itself when the data changes.").arg(ct, titleText, t);
            continue;
        }
        if (kind == QLatin1String("kpi") || kind == QLatin1String("gauge")) {
            QString t = str(it, "table").isEmpty() ? m_table : findTable(str(it, "table"), QObject::tr("the total"));
            if (t.isEmpty()) continue;
            QString vt = str(it, "valueColumn");
            if (vt.isEmpty()) vt = str(it, "column");
            QString value = vt.isEmpty() ? QString() : findColumn(t, vt, QObject::tr("the total \"%1\"").arg(str(it, "title")));
            if (!vt.isEmpty() && value.isEmpty()) continue;
            QString a = agg(str(it, "aggregate"), value.isEmpty() ? QStringLiteral("count") : QStringLiteral("sum"));
            if (!value.isEmpty() && (a == QLatin1String("sum") || a == QLatin1String("avg")) && !isNumericType(m_data.type(t, value))) {
                note(QObject::tr("%1 is not a number, so the card counts rows instead.").arg(value));
                value.clear();
            }
            if (value.isEmpty()) a = QStringLiteral("count");
            QString filter = str(it, "filter");
            if (!filter.isEmpty() && !m_data.validWhere(t, filter)) {
                note(QObject::tr("The condition \"%1\" does not work on %2 and was left out.").arg(filter, t));
                filter.clear();
                clean.remove(QStringLiteral("filter"));
            }
            QString titleText = str(it, "title");
            if (titleText.isEmpty()) titleText = a == QLatin1String("count") ? QObject::tr("Number of %1").arg(t)
                                                 : QStringLiteral("%1 %2").arg(a == QLatin1String("avg") ? QObject::tr("Average") : a == QLatin1String("sum") ? QObject::tr("Total") : a == QLatin1String("min") ? QObject::tr("Lowest") : QObject::tr("Highest"), pretty(value));
            QueryTpl qt;
            qt.table = t;
            qt.head = QStringLiteral("SELECT %1 FROM %2").arg(aggSql(a, value), q(t));
            qt.baseWhere = filter;
            bool gauge = kind == QLatin1String("gauge");
            WidgetItem w = make(gauge ? QStringLiteral("Gauge") : QStringLiteral("KpiCard"),
                                nameFor(gauge ? QStringLiteral("Gauge") : QStringLiteral("KpiCard"), titleText));
            w.props[QStringLiteral("title")] = titleText;
            w.props[QStringLiteral("bindQuery")] = qt.head + (filter.isEmpty() ? QString() : QStringLiteral(" WHERE ") + filter);
            int decimals = a == QLatin1String("avg") ? 2 : 0;
            if (it.contains(QLatin1String("decimals"))) decimals = qBound(0, it.value(QLatin1String("decimals")).toInt(), 6);
            w.props[QStringLiteral("decimals")] = decimals;
            if (!str(it, "prefix").isEmpty()) w.props[QStringLiteral("prefix")] = str(it, "prefix");
            if (!str(it, "suffix").isEmpty()) w.props[QStringLiteral("suffix")] = str(it, "suffix");
            if (gauge) {
                double mx = it.value(QLatin1String("maximum")).toDouble(0);
                if (mx <= 0 && m_data.db) {
                    QVariant v = m_data.db->scalar(w.props.value(QStringLiteral("bindQuery")).toString());
                    double cur = v.toDouble();
                    mx = 100;
                    while (mx < cur * 1.2) mx *= 10;
                }
                w.props[QStringLiteral("maximum")] = mx > 0 ? mx : 100.0;
            }
            qt.widget = w.name;
            m_queries << qt;
            Block b;
            if (gauge) { b.group = GInline; b.inlineKey = QStringLiteral("gauge"); w.geometry.setSize(QSize(220, 150)); }
            else { b.group = GInline; b.inlineKey = QStringLiteral("kpi"); w.geometry.setSize(QSize(200, 90)); }
            b.widgets << w;
            b.w = w.geometry.width();
            b.h = w.geometry.height();
            addBlock(b, it);
            clean[QStringLiteral("table")] = t;
            if (value.isEmpty()) clean.remove(QStringLiteral("valueColumn")); else clean[QStringLiteral("valueColumn")] = value;
            clean[QStringLiteral("aggregate")] = a;
            clean[QStringLiteral("title")] = titleText;
            m_cleanItems << clean;
            m_out.summary << QObject::tr("A %1 \"%2\" (%3 of %4%5), always up to date.")
                                 .arg(gauge ? QObject::tr("gauge") : QObject::tr("card"), titleText,
                                      a == QLatin1String("count") ? QObject::tr("number of rows") : a + QLatin1Char(' ') + value, t,
                                      filter.isEmpty() ? QString() : QObject::tr(" where %1").arg(filter));
            continue;
        }
        if (kind == QLatin1String("pivot") || kind == QLatin1String("tree")) {
            QString t = str(it, "table").isEmpty() ? m_table : findTable(str(it, "table"), QObject::tr("the summary table"));
            if (t.isEmpty()) continue;
            bool pivot = kind == QLatin1String("pivot");
            WidgetItem w = make(pivot ? QStringLiteral("PivotTable") : QStringLiteral("TreeView"), QString());
            w.props[QStringLiteral("bindTable")] = t;
            QString value = str(it, "valueColumn").isEmpty() ? QString() : findColumn(t, str(it, "valueColumn"), QObject::tr("the summary values"));
            if (!value.isEmpty() && !isNumericType(m_data.type(t, value))) value.clear();
            if (pivot) {
                QString rows = findColumn(t, str(it, "labelColumn").isEmpty() ? str(it, "column") : str(it, "labelColumn"), QObject::tr("the pivot table"));
                if (rows.isEmpty()) { note(QObject::tr("Left out a pivot table: it needs a column for its rows.")); continue; }
                QString cols = str(it, "columnField").isEmpty() ? QString() : findColumn(t, str(it, "columnField"), QObject::tr("the pivot columns"));
                w.props[QStringLiteral("rowField")] = rows;
                w.props[QStringLiteral("columnField")] = cols;
                w.props[QStringLiteral("valueField")] = value;
                w.props[QStringLiteral("aggregate")] = value.isEmpty() ? QStringLiteral("count") : agg(str(it, "aggregate"), QStringLiteral("sum"));
                w.name = nameFor(w.type, rows);
                m_out.summary << QObject::tr("A pivot table of %1 by %2%3.").arg(value.isEmpty() ? QObject::tr("counts") : value, rows,
                                                                              cols.isEmpty() ? QString() : QObject::tr(" and %1").arg(cols));
                clean[QStringLiteral("labelColumn")] = rows;
            } else {
                QStringList groups;
                foreach (const QString &g, strList(it.value(QLatin1String("columns"))) + strList(it.value(QLatin1String("column")))) {
                    QString c = findColumn(t, g, QObject::tr("the tree"));
                    if (!c.isEmpty() && !groups.contains(c)) groups << c;
                }
                if (groups.isEmpty()) { note(QObject::tr("Left out a tree: it needs the columns to group by.")); continue; }
                w.props[QStringLiteral("groupColumns")] = groups.join(QStringLiteral(", "));
                w.props[QStringLiteral("valueField")] = value;
                w.name = nameFor(w.type, groups.first());
                m_out.summary << QObject::tr("A tree grouping %1 by %2.").arg(t, groups.join(QStringLiteral(" > ")));
                clean[QStringLiteral("columns")] = QJsonArray::fromStringList(groups);
            }
            w.geometry.setSize(QSize(400, 240));
            Block b;
            b.group = pivot ? GFull : GHalf;
            b.widgets << w;
            b.stretch = 0;
            b.h = 240;
            addBlock(b, it);
            clean[QStringLiteral("table")] = t;
            m_cleanItems << clean;
            continue;
        }
        if (kind == QLatin1String("navigator")) {
            QString t = str(it, "table").isEmpty() ? m_table : findTable(str(it, "table"), QObject::tr("the record buttons"));
            if (t.isEmpty() || m_hasNavigator) continue;
            m_hasNavigator = true;
            WidgetItem w = make(QStringLiteral("RecordNavigator"), nameFor(QStringLiteral("RecordNavigator"), t));
            w.props[QStringLiteral("bindTable")] = t;
            Block b;
            b.group = GInline;
            b.inlineKey = QStringLiteral("nav");
            b.widgets << w;
            b.w = w.geometry.width();
            b.h = w.geometry.height();
            addBlock(b, it);
            clean[QStringLiteral("table")] = t;
            m_cleanItems << clean;
            m_out.summary << QObject::tr("Record buttons for %1: first, previous, next, last, new, delete and save.").arg(t);
            continue;
        }
        if (kind == QLatin1String("calc")) {
            QString expr = str(it, "expression");
            if (expr.isEmpty()) expr = str(it, "formula");
            if (expr.startsWith(QLatin1Char('='))) expr = expr.mid(1);
            QString caption = str(it, "label");
            if (caption.isEmpty()) caption = str(it, "title");
            if (caption.isEmpty()) caption = QObject::tr("Result");
            // [Column] references must be boxes of this form
            QString js = expr;
            QStringList used;
            bool ok = !expr.isEmpty();
            QRegularExpression ref(QStringLiteral("\\[([^\\]]+)\\]"));
            QRegularExpressionMatchIterator mi = ref.globalMatch(expr);
            while (mi.hasNext()) {
                QRegularExpressionMatch m = mi.next();
                QStringList cols;
                foreach (const FieldInfo &f, m_fields) cols << f.column;
                QString c = closestName(m.captured(1), cols);
                QString w;
                foreach (const FieldInfo &f, m_fields) if (f.column == c) w = f.widget;
                if (w.isEmpty()) { note(QObject::tr("The calculation \"%1\" needs a box for %2 on the form; it was left out.").arg(caption, m.captured(1))); ok = false; break; }
                js.replace(m.captured(0), QStringLiteral("Number(%1.value)").arg(w));
                used << w;
            }
            QString rest = js;
            rest.remove(QRegularExpression(QStringLiteral("Number\\(\\w+\\.value\\)")));
            if (ok && !QRegularExpression(QStringLiteral("^[0-9+\\-*/(). %]*$")).match(rest).hasMatch()) {
                note(QObject::tr("The calculation \"%1\" may only use boxes in [brackets], numbers and + - * / ( ); it was left out.").arg(caption));
                ok = false;
            }
            QString err;
            if (ok && !checkJs(QStringLiteral("var v = (%1);").arg(js), &err)) {
                note(QObject::tr("The calculation \"%1\" is not complete (%2); it was left out.").arg(caption, err));
                ok = false;
            }
            if (!ok) continue;
            if (used.isEmpty()) { note(QObject::tr("The calculation \"%1\" uses no box of the form; it was left out.").arg(caption)); continue; }
            int decimals = it.contains(QLatin1String("decimals")) ? qBound(0, it.value(QLatin1String("decimals")).toInt(), 6) : 2;
            WidgetItem w = make(QStringLiteral("Label"), nameFor(QStringLiteral("Label"), caption));
            w.props[QStringLiteral("text")] = QString();
            w.props[QStringLiteral("bold")] = true;
            w.props[QStringLiteral("textColor")] = QStringLiteral("#1F6FB2");
            m_calcs << QStringLiteral("var v%1 = %2;\n%3.text = isFinite(v%1) ? v%1.toFixed(%4) : \"\";").arg(m_calcs.size()).arg(js, w.name).arg(decimals);
            foreach (const QString &u, used) m_calcInputs.insert(u);
            Block b;
            b.group = GFields;
            WidgetItem cap = make(QStringLiteral("Label"), m_names.take(QStringLiteral("lbl") + identifier(caption, QStringLiteral("Result")) + QStringLiteral("Caption")));
            cap.props[QStringLiteral("text")] = caption;
            b.widgets << cap << w;
            m_blocks << b;
            clean[QStringLiteral("expression")] = expr;
            clean[QStringLiteral("label")] = caption;
            m_cleanItems << clean;
            m_out.summary << QObject::tr("\"%1\" is worked out by itself as %2.").arg(caption, expr);
            continue;
        }
        if (kind == QLatin1String("button")) {
            QString text = str(it, "text");
            if (text.isEmpty()) text = str(it, "label");
            QString a = norm(str(it, "action"));
            if (a.isEmpty()) a = norm(text);
            struct { const char *word; const char *action; } map[] = {
                {"save", "save"}, {"add", "save"}, {"insert", "save"}, {"submit", "save"}, {"register", "save"}, {"create", "save"}, {"store", "save"}, {"ok", "save"},
                {"new", "new"}, {"clear", "clear"}, {"reset", "clear"}, {"empty", "clear"},
                {"delete", "delete"}, {"remove", "delete"}, {"erase", "delete"},
                {"refresh", "refresh"}, {"reload", "refresh"}, {"update", "refresh"},
                {"exportexcel", "export"}, {"export", "export"}, {"excel", "export"}, {"download", "export"},
                {"import", "import"}, {"load", "import"}, {"upload", "import"},
                {"report", "report"}, {"analysis", "report"}, {"analyse", "report"}, {"analyze", "report"},
                {"showform", "showForm"}, {"open", "showForm"}, {"goto", "showForm"}, {"go", "showForm"}, {"form", "showForm"},
                {"close", "quit"}, {"quit", "quit"}, {"exit", "quit"},
                {"message", "message"}, {"msg", "message"}, {"show", "message"}, {"hello", "message"},
                {"runmacro", "runMacro"}, {"macro", "runMacro"}, {"custom", "custom"}, {"code", "custom"}, {"run", "custom"}, {0, 0}};
            QString action;
            for (int i = 0; map[i].word && action.isEmpty(); ++i) if (a == QLatin1String(map[i].word)) action = QLatin1String(map[i].action);
            for (int i = 0; map[i].word && action.isEmpty(); ++i) if (a.startsWith(QLatin1String(map[i].word))) action = QLatin1String(map[i].action);
            if (action.isEmpty()) {
                QStringList words;
                for (int i = 0; map[i].word; ++i) words << QLatin1String(map[i].word);
                QString c = closestName(a, words);
                for (int i = 0; map[i].word && action.isEmpty(); ++i) if (c == QLatin1String(map[i].word)) action = QLatin1String(map[i].action);
            }
            if (!str(it, "code").isEmpty() && (action.isEmpty() || norm(str(it, "action")) == QLatin1String("custom"))) action = QStringLiteral("custom");
            if (action.isEmpty()) action = QStringLiteral("message");
            QString arg = str(it, "arg");
            QString t = str(it, "table").isEmpty() ? m_table : findTable(str(it, "table"), QObject::tr("the button \"%1\"").arg(text));
            QString type = QStringLiteral("Button");
            if (action == QLatin1String("export")) type = QStringLiteral("ExcelExport");
            else if (action == QLatin1String("import")) type = QStringLiteral("ExcelImport");
            else if (action == QLatin1String("report")) type = QStringLiteral("ReportButton");
            if (text.isEmpty()) {
                text = action == QLatin1String("save") ? QObject::tr("Save") : action == QLatin1String("delete") ? QObject::tr("Delete")
                     : action == QLatin1String("clear") ? QObject::tr("Clear") : action == QLatin1String("new") ? QObject::tr("New")
                     : action == QLatin1String("export") ? QObject::tr("Export to Excel") : action == QLatin1String("import") ? QObject::tr("Import Excel")
                     : action == QLatin1String("report") ? QObject::tr("Report") : action == QLatin1String("quit") ? QObject::tr("Close")
                     : action == QLatin1String("refresh") ? QObject::tr("Refresh") : QObject::tr("Button");
            }
            if (action == QLatin1String("save") && m_mode == QLatin1String("add") && m_hasSave) { note(QObject::tr("The form already has a save button.")); continue; }
            WidgetItem w = make(type, nameFor(type == QLatin1String("Button") ? QStringLiteral("Button") : QStringLiteral("Button"), text));
            w.props[QStringLiteral("text")] = text;
            w.geometry.setSize(QSize(qBound(96, text.size() * 8 + 28, 220), 32));
            QString describe;
            if (action == QLatin1String("export")) {
                if (!t.isEmpty()) w.props[QStringLiteral("sourceTables")] = t;
                describe = QObject::tr("saves %1 as an Excel file", "button").arg(t.isEmpty() ? QObject::tr("all tables") : t);
            } else if (action == QLatin1String("import")) {
                describe = QObject::tr("imports an Excel file into the database");
            } else if (action == QLatin1String("report")) {
                if (!t.isEmpty()) w.props[QStringLiteral("reportTables")] = t;
                describe = QObject::tr("opens an analysis report of %1 with charts and recommendations").arg(t.isEmpty() ? QObject::tr("the data") : t);
            } else if (action == QLatin1String("refresh")) {
                w.props[QStringLiteral("action")] = QStringLiteral("refresh");
                describe = QObject::tr("reloads the data");
            } else if (action == QLatin1String("quit")) {
                w.props[QStringLiteral("action")] = QStringLiteral("quit");
                describe = QObject::tr("closes the app");
            } else if (action == QLatin1String("showForm")) {
                QStringList forms;
                foreach (const FormModel &f, m_project.forms) if (f.name.compare(m_replacing, Qt::CaseInsensitive)) forms << f.name;
                QString target = closestName(arg.isEmpty() ? text : arg, forms);
                if (target.isEmpty()) { note(QObject::tr("The button \"%1\" should open another form, but there is no form called \"%2\"; it was left out.").arg(text, arg)); continue; }
                w.props[QStringLiteral("action")] = QStringLiteral("showForm");
                w.props[QStringLiteral("actionArg")] = target;
                arg = target;
                describe = QObject::tr("opens the form %1").arg(target);
            } else if (action == QLatin1String("runMacro")) {
                w.props[QStringLiteral("action")] = QStringLiteral("runMacro");
                w.props[QStringLiteral("actionArg")] = arg;
                describe = QObject::tr("runs the macro %1").arg(arg);
            } else if (action == QLatin1String("message")) {
                QString msg = arg.isEmpty() ? text : arg;
                handler(w.name, QStringLiteral("clicked"), QString(), QObject::tr("\"%1\" button: shows a message.").arg(text),
                        QStringLiteral("app.message(%1);").arg(jsStr(msg)));
                describe = QObject::tr("shows the message \"%1\"").arg(msg);
            } else if (action == QLatin1String("custom")) {
                QString code = str(it, "code");
                QString err;
                if (code.isEmpty() || !checkJs(code, &err)) {
                    note(QObject::tr("The code of the button \"%1\" has a mistake (%2), so the button does nothing yet.").arg(text, err.isEmpty() ? QObject::tr("no code") : err));
                    clean.remove(QStringLiteral("code"));
                    describe = QObject::tr("does nothing yet");
                } else {
                    handler(w.name, QStringLiteral("clicked"), QString(), QObject::tr("\"%1\" button.").arg(text), code.trimmed());
                    describe = QObject::tr("runs its own code");
                }
            } else {
                // save / new / clear / delete: code written in writeCode() once all boxes are known
                w.props[QStringLiteral("toolTip")] = action;   // replaced in finishButtons()
                if (action == QLatin1String("save")) m_hasSave = true;
                if (action == QLatin1String("clear")) m_needClear = true;
            }
            clean[QStringLiteral("action")] = action;
            clean[QStringLiteral("text")] = text;
            if (!arg.isEmpty()) clean[QStringLiteral("arg")] = arg;
            if (!describe.isEmpty()) m_out.summary << QObject::tr("\"%1\" button: %2.").arg(text, describe);
            Block b;
            b.group = GInline;
            b.inlineKey = QStringLiteral("buttons");
            b.widgets << w;
            b.w = w.geometry.width();
            b.h = 32;
            addBlock(b, it);
            m_cleanItems << clean;
            continue;
        }
        if (kind == QLatin1String("widget")) {
            QString type = wtype.isEmpty() ? widgetTypeFor(str(it, "type")) : wtype;
            if (type.isEmpty()) type = widgetTypeFor(str(it, "widget"));
            const WidgetType *wt = WidgetRegistry::instance().type(type);
            if (!wt) { note(QObject::tr("Left out a widget of unknown type \"%1\".").arg(str(it, "type"))); continue; }
            QString want = str(it, "name");
            QString name = validName(want) ? m_names.take(want)
                         : nameFor(type, str(it, "text").isEmpty() ? str(it, "title") : str(it, "text"));
            if (!want.isEmpty() && name != want) note(QObject::tr("The name %1 was taken, so the widget is called %2.").arg(want, name));
            WidgetItem w = make(type, name);
            QJsonObject props = it.value(QLatin1String("props")).toObject();
            static const char *textKeys[] = {"text", "title", 0};
            for (int ki = 0; textKeys[ki]; ++ki) {
                const char *k = textKeys[ki];
                if (!str(it, k).isEmpty() && wt->prop(QLatin1String(k)) && !props.contains(QLatin1String(k))) props[QLatin1String(k)] = str(it, k);
            }
            QJsonObject cleanProps;
            QString wTable = m_table;
            if (props.contains(QStringLiteral("bindTable"))) wTable = m_data.table(props.value(QStringLiteral("bindTable")).toString());
            for (QJsonObject::const_iterator pi = props.constBegin(); pi != props.constEnd(); ++pi) {
                QStringList names;
                foreach (const PropDef &p, wt->props) names << p.name;
                QString pn = closestName(pi.key(), names);
                const PropDef *pd = pn.isEmpty() ? 0 : wt->prop(pn);
                if (!pd) { note(QObject::tr("%1 has no setting \"%2\"; it was left out.").arg(wt->displayName, pi.key())); continue; }
                QJsonValue v = pi.value();
                QVariant val;
                const QString pt = pd->type;
                if (pt == QLatin1String("int")) val = v.isString() ? v.toString().toInt() : v.toInt();
                else if (pt == QLatin1String("double")) val = v.isString() ? v.toString().toDouble() : v.toDouble();
                else if (pt == QLatin1String("bool")) val = v.isString() ? (v.toString().toLower() == QLatin1String("true") || v.toString() == QLatin1String("1")) : v.toBool();
                else if (pt == QLatin1String("list")) val = strList(v);
                else if (pt == QLatin1String("enum")) {
                    QString e = closestName(v.toString(), pd->options);
                    if (e.isEmpty()) { note(QObject::tr("\"%1\" is not a choice for %2; kept %3.").arg(v.toString(), pd->name, pd->def.toString())); continue; }
                    val = e;
                } else if (pt == QLatin1String("table")) {
                    QString tt = m_data.table(v.toString());
                    if (tt.isEmpty()) { note(QObject::tr("There is no table called \"%1\" for %2.").arg(v.toString(), name)); continue; }
                    val = tt;
                    wTable = tt;
                } else if (pt == QLatin1String("column")) {
                    QString cc = m_data.column(wTable, v.toString());
                    if (cc.isEmpty()) { note(QObject::tr("%1 has no column like \"%2\" (for %3).").arg(wTable, v.toString(), name)); continue; }
                    val = cc;
                } else if (pt == QLatin1String("sql")) {
                    if (!m_data.validSelect(v.toString())) { note(QObject::tr("The query of %1 does not work and was left out.").arg(name)); continue; }
                    val = v.toString();
                } else if (pt == QLatin1String("color")) {
                    QString c = v.toString().trimmed();
                    if (!QRegularExpression(QStringLiteral("^(#[0-9A-Fa-f]{3}|#[0-9A-Fa-f]{6}|[a-zA-Z]+)$")).match(c).hasMatch()) continue;
                    val = c;
                } else if (pt == QLatin1String("form")) {
                    QStringList forms;
                    foreach (const FormModel &f, m_project.forms) forms << f.name;
                    QString f = closestName(v.toString(), forms);
                    if (f.isEmpty()) continue;
                    val = f;
                } else if (pt == QLatin1String("widget")) {
                    val = v.toString();
                } else {
                    val = v.isString() ? v.toString() : v.toVariant().toString();
                }
                w.props[pd->name] = val;
                cleanProps[pd->name] = QJsonValue::fromVariant(val);
            }
            if (it.contains(QLatin1String("w")) && it.contains(QLatin1String("h")))
                w.geometry.setSize(QSize(qBound(8, it.value(QLatin1String("w")).toInt(), 2000), qBound(4, it.value(QLatin1String("h")).toInt(), 2000)));
            // event code
            QJsonObject events = it.value(QLatin1String("events")).toObject();
            if (!str(it, "code").isEmpty() && !wt->events.isEmpty() && !events.contains(wt->events.first())) events[wt->events.first()] = str(it, "code");
            QJsonObject cleanEvents;
            for (QJsonObject::const_iterator ei = events.constBegin(); ei != events.constEnd(); ++ei) {
                QString ev = closestName(ei.key(), wt->events);
                QString err;
                if (ev.isEmpty()) { note(QObject::tr("%1 has no event \"%2\".").arg(wt->displayName, ei.key())); continue; }
                if (!checkJs(ei.value().toString(), &err)) { note(QObject::tr("The %1 code of %2 has a mistake (%3) and was left out.").arg(ev, name, err)); continue; }
                QString args = ev == QLatin1String("changed") || ev == QLatin1String("selected") || ev == QLatin1String("picked") ? QStringLiteral("value") : QString();
                handler(name, ev, args, QString(), ei.value().toString().trimmed());
                cleanEvents[ev] = ei.value().toString();
            }
            Block b;
            b.group = GInline;
            b.inlineKey = QStringLiteral("widgets");
            b.widgets << w;
            b.w = w.geometry.width();
            b.h = w.geometry.height();
            if (b.w > 500 || type == QLatin1String("AiAssistant")) { b.group = GFull; b.stretch = -1; }
            addBlock(b, it);
            clean[QStringLiteral("type")] = type;
            clean[QStringLiteral("name")] = name;
            clean[QStringLiteral("props")] = cleanProps;
            if (cleanEvents.isEmpty()) clean.remove(QStringLiteral("events")); else clean[QStringLiteral("events")] = cleanEvents;
            clean.remove(QStringLiteral("code"));
            m_cleanItems << clean;
            if (type == QLatin1String("AiAssistant"))
                m_out.summary << QObject::tr("The AI assistant (%1): the app's users pick an analysis of the app's data (report, red flags, critical issues, "
                                             "recommendations, top and bottom performers, trends) or ask about it in their own words. It works offline "
                                             "and refuses anything that is not about this data.").arg(name);
            else if (b.group != GFixed || !it.contains(QLatin1String("x"))) m_out.summary << QObject::tr("A %1 (%2).").arg(wt->displayName.toLower(), name);
            continue;
        }
    }

    // ---- things a working form needs that were not asked for
    if (!m_fields.isEmpty() && m_mode == QLatin1String("add") && !m_hasSave) {
        WidgetItem w = make(QStringLiteral("Button"), nameFor(QStringLiteral("Button"), QStringLiteral("Save")));
        w.props[QStringLiteral("text")] = QObject::tr("Save");
        w.props[QStringLiteral("toolTip")] = QStringLiteral("save");
        w.geometry.setSize(QSize(110, 32));
        Block b;
        b.group = GInline;
        b.inlineKey = QStringLiteral("buttons");
        b.widgets << w;
        b.w = 110;
        b.h = 32;
        // right after the last field
        int at = m_blocks.size();
        for (int i = 0; i < m_blocks.size(); ++i) if (m_blocks.at(i).group == GFields) at = i + 1;
        m_blocks.insert(at, b);
        m_hasSave = true;
        QJsonObject c;
        c[QStringLiteral("kind")] = QStringLiteral("button");
        c[QStringLiteral("text")] = QObject::tr("Save");
        c[QStringLiteral("action")] = QStringLiteral("save");
        m_cleanItems << c;
        note(QObject::tr("Added a Save button so what is typed in the boxes can be stored."));
    }
    if (!m_fields.isEmpty() && m_mode == QLatin1String("edit") && !m_hasNavigator && gridFor(m_table).isEmpty()) {
        WidgetItem w = make(QStringLiteral("RecordNavigator"), nameFor(QStringLiteral("RecordNavigator"), m_table));
        w.props[QStringLiteral("bindTable")] = m_table;
        Block b;
        b.group = GInline;
        b.inlineKey = QStringLiteral("nav");
        b.widgets << w;
        b.w = w.geometry.width();
        b.h = w.geometry.height();
        int at = m_blocks.size();
        for (int i = 0; i < m_blocks.size(); ++i) if (m_blocks.at(i).group == GFields) at = i + 1;
        m_blocks.insert(at, b);
        m_hasNavigator = true;
        QJsonObject c;
        c[QStringLiteral("kind")] = QStringLiteral("navigator");
        c[QStringLiteral("table")] = m_table;
        m_cleanItems << c;
        note(QObject::tr("Added record buttons (next, previous, new, delete) so you can move through %1.").arg(m_table));
    }
    if (!m_fields.isEmpty()) {
        QStringList caps;
        foreach (const FieldInfo &f, m_fields) caps << f.caption;
        m_out.summary.prepend(m_mode == QLatin1String("add") ? QObject::tr("Boxes to type a new %1 record: %2.").arg(m_table, caps.join(QStringLiteral(", ")))
                            : m_mode == QLatin1String("view") ? QObject::tr("Shows the current %1 record: %2.").arg(m_table, caps.join(QStringLiteral(", ")))
                            : QObject::tr("Boxes showing the current %1 record; changes are saved straight away: %2.").arg(m_table, caps.join(QStringLiteral(", "))));
    }

    if (m_blocks.isEmpty()) {
        m_out.errors << QObject::tr("Nothing could be built from this request. Try naming what the form should show, for example "
                                    "\"a form to add customers with name and city\" or \"sales by region chart\".");
        return m_out;
    }

    finishButtons();
    if (m_blocks.isEmpty()) {
        m_out.errors << QObject::tr("Nothing could be built from this request.");
        return m_out;
    }
    writeCode();
    layout();

    // ---- the form
    FormModel &f = m_out.form;
    f.name = m_formName;
    f.title = title;
    f.background = str(m_in, "background");
    if (!f.background.isEmpty() && !QRegularExpression(QStringLiteral("^(#[0-9A-Fa-f]{3}|#[0-9A-Fa-f]{6}|[a-zA-Z]+)$")).match(f.background).hasMatch())
        f.background.clear();
    foreach (const Block &b, m_blocks) foreach (const WidgetItem &w, b.widgets) f.widgets << w;

    QJsonObject spec;
    spec[QStringLiteral("title")] = title;
    spec[QStringLiteral("formName")] = m_formName;
    if (!m_table.isEmpty()) spec[QStringLiteral("table")] = m_table;
    spec[QStringLiteral("mode")] = m_mode;
    if (m_in.contains(QLatin1String("width"))) spec[QStringLiteral("width")] = f.width;
    if (!f.background.isEmpty()) spec[QStringLiteral("background")] = f.background;
    spec[QStringLiteral("items")] = m_cleanItems;
    if (!str(m_in, "message").isEmpty()) spec[QStringLiteral("message")] = str(m_in, "message");
    m_out.spec = spec;
    m_out.ok = true;
    return m_out;
}

void Compiler::finishButtons()
{
    QStringList removed;
    for (int bi = 0; bi < m_blocks.size(); ++bi) {
        for (int wi = 0; wi < m_blocks[bi].widgets.size(); ++wi) {
            WidgetItem &w = m_blocks[bi].widgets[wi];
            if (w.type != QLatin1String("Button")) continue;
            const QString action = w.props.value(QStringLiteral("toolTip")).toString();
            if (action != QLatin1String("save") && action != QLatin1String("new") && action != QLatin1String("clear") && action != QLatin1String("delete")) continue;
            w.props[QStringLiteral("toolTip")] = QString();
            const QString text = w.props.value(QStringLiteral("text")).toString();
            const QString clearFn = QStringLiteral("clearBoxes_%1").arg(m_formName);
            if (action == QLatin1String("save")) {
                if (m_fields.isEmpty()) {
                    note(QObject::tr("Left out the button \"%1\": the form has no boxes to save.").arg(text));
                    removed << w.name;
                    continue;
                }
                if (m_mode != QLatin1String("add")) {
                    handler(w.name, QStringLiteral("clicked"), QString(), QObject::tr("\"%1\" button: edits are written to %2 as you type; this reloads every view.").arg(text, m_table),
                            QStringLiteral("app.refresh();\napp.setStatus(%1);").arg(jsStr(QObject::tr("Saved."))));
                    m_out.summary << QObject::tr("\"%1\" button: saves and reloads the data.").arg(text);
                    continue;
                }
                QStringList body, checks, values;
                foreach (const FieldInfo &f, m_fields) {
                    if (f.required) {
                        QString empty = (f.type == QLatin1String("CheckBox") || f.type == QLatin1String("ToggleSwitch")) ? QString()
                                      : QStringLiteral("String(%1.value).replace(/^\\s+|\\s+$/g, \"\") === \"\"").arg(f.widget);
                        if (!empty.isEmpty())
                            checks << QStringLiteral("if (%1) {\n    app.message(%2);\n    %3.focus();\n    return;\n}")
                                          .arg(empty, jsStr(QObject::tr("Please fill in %1.").arg(f.caption)), f.widget);
                    }
                    QString val = QStringLiteral("%1.value").arg(f.widget);
                    if (f.type == QLatin1String("CheckBox") || f.type == QLatin1String("ToggleSwitch")) val = QStringLiteral("%1.checked ? 1 : 0").arg(f.widget);
                    values << QStringLiteral("    %1: %2").arg(jsStr(f.column), val);
                }
                body << checks;
                body << QStringLiteral("var id = db.insert(%1, {\n%2\n});").arg(jsStr(m_table), values.join(QStringLiteral(",\n")));
                body << QStringLiteral("if (id === undefined || id === null || id === false) return;   // the error is shown in the Output window");
                body << QStringLiteral("app.setStatus(%1);").arg(jsStr(QObject::tr("Saved a new record in %1.").arg(m_table)));
                body << QStringLiteral("%1();").arg(clearFn);
                m_needClear = true;
                QStringList req;
                foreach (const FieldInfo &f, m_fields) if (f.required) req << f.caption;
                handler(w.name, QStringLiteral("clicked"), QString(), QObject::tr("\"%1\" button: adds what is typed in the boxes as a new record of %2.").arg(text, m_table),
                        body.join(QLatin1Char('\n')));
                m_out.summary << QObject::tr("\"%1\" button: %2adds the record to %3 and empties the boxes.")
                                     .arg(text, req.isEmpty() ? QString() : QObject::tr("checks that %1 %2 filled in, then ").arg(req.join(QStringLiteral(", ")), req.size() == 1 ? QObject::tr("is") : QObject::tr("are")), m_table);
            } else if (action == QLatin1String("clear") || (action == QLatin1String("new") && m_mode == QLatin1String("add"))) {
                if (m_fields.isEmpty()) continue;
                m_needClear = true;
                handler(w.name, QStringLiteral("clicked"), QString(), QObject::tr("\"%1\" button: empties the boxes.").arg(text), QStringLiteral("%1();").arg(clearFn));
                m_out.summary << QObject::tr("\"%1\" button: empties the boxes.").arg(text);
            } else if (action == QLatin1String("new")) {
                handler(w.name, QStringLiteral("clicked"), QString(), QObject::tr("\"%1\" button: adds an empty record to %2 and shows it.").arg(text, m_table),
                        QStringLiteral("db.insert(%1, {});\napp.refresh();\ndb.setCurrent(%1, db.count(%1) - 1);").arg(jsStr(m_table)));
                m_out.summary << QObject::tr("\"%1\" button: starts a new %2 record.").arg(text, m_table);
            } else if (action == QLatin1String("delete")) {
                if (!m_data.hasColumn(m_table, QStringLiteral("_id"))) {
                    note(QObject::tr("%1 has no record numbers (_id), so the button \"%2\" cannot delete; it does nothing.").arg(m_table, text));
                    continue;
                }
                QString grid = gridFor(m_table);
                QString pick = grid.isEmpty() ? QStringLiteral("var row = db.current(%1);").arg(jsStr(m_table))
                                              : QStringLiteral("var row = %1.selectedRow();").arg(grid);
                handler(w.name, QStringLiteral("clicked"), QString(),
                        QObject::tr("\"%1\" button: deletes the selected record of %2 after asking.").arg(text, m_table),
                        QStringLiteral("%1\nif (!row || row._id === undefined || row._id === null) {\n    app.message(%2);\n    return;\n}\n"
                                       "if (!app.confirm(%3)) return;\ndb.remove(%4, \"_id = ?\", [row._id]);\napp.setStatus(%5);")
                            .arg(pick, jsStr(grid.isEmpty() ? QObject::tr("There is no record to delete.") : QObject::tr("Click the row to delete first.")),
                                 jsStr(QObject::tr("Delete the selected record?")), jsStr(m_table), jsStr(QObject::tr("Deleted."))));
                m_out.summary << QObject::tr("\"%1\" button: deletes the %2 record (asks first).").arg(text, grid.isEmpty() ? QObject::tr("current") : QObject::tr("selected"));
            }
        }
    }
    if (removed.isEmpty()) return;
    for (int bi = m_blocks.size() - 1; bi >= 0; --bi) {
        for (int wi = m_blocks[bi].widgets.size() - 1; wi >= 0; --wi)
            if (removed.contains(m_blocks[bi].widgets.at(wi).name)) m_blocks[bi].widgets.removeAt(wi);
        if (m_blocks[bi].widgets.isEmpty()) m_blocks.removeAt(bi);
    }
    for (int i = m_cleanItems.size() - 1; i >= 0; --i) {
        QJsonObject o = m_cleanItems.at(i).toObject();
        if (o.value(QStringLiteral("kind")).toString() == QLatin1String("button") && o.value(QStringLiteral("action")).toString() == QLatin1String("save")) m_cleanItems.removeAt(i);
    }
}

void Compiler::writeCode()
{
    // clearing the boxes
    if (m_needClear && !m_fields.isEmpty()) {
        QStringList lines;
        foreach (const FieldInfo &f, m_fields) {
            if (f.type == QLatin1String("CheckBox") || f.type == QLatin1String("ToggleSwitch")) lines << QStringLiteral("%1.checked = false;").arg(f.widget);
            else if (f.type == QLatin1String("SpinBox") || f.type == QLatin1String("DoubleSpinBox") || f.type == QLatin1String("Slider") || f.type == QLatin1String("Dial"))
                lines << QStringLiteral("%1.value = 0;").arg(f.widget);
            else if (f.type == QLatin1String("DateEdit")) lines << QStringLiteral("%1.value = app.today();").arg(f.widget);
            else if (f.type == QLatin1String("DateTimeEdit") || f.type == QLatin1String("TimeEdit")) lines << QStringLiteral("%1.value = app.now();").arg(f.widget);
            else if (f.type == QLatin1String("ComboBox")) lines << QStringLiteral("%1.currentIndex = -1;").arg(f.widget);
            else lines << QStringLiteral("%1.value = \"\";").arg(f.widget);
        }
        lines << QStringLiteral("%1.focus();").arg(m_fields.first().widget);
        QString f = QStringLiteral("// Empties the boxes of the form.\nfunction clearBoxes_%1() {\n").arg(m_formName);
        foreach (const QString &l, lines) f += QStringLiteral("    ") + l + QLatin1Char('\n');
        f += QStringLiteral("}\n");
        m_functions.prepend(f);
    }
    // filters: every drop-down filter of a table narrows that table's grids, cards and charts
    QStringList filterTables;
    for (int i = 0; i < m_filterTables.size(); ++i) if (!filterTables.contains(m_filterTables.at(i).second)) filterTables << m_filterTables.at(i).second;
    foreach (const QString &t, filterTables) {
        QString fn = QStringLiteral("applyFilters_%1_%2").arg(m_formName, identifier(t, QStringLiteral("Data")));
        QStringList lines;
        lines << QStringLiteral("var parts = [];");
        for (int i = 0; i < m_filterTables.size(); ++i) {
            if (m_filterTables.at(i).second != t) continue;
            const QString combo = m_filterTables.at(i).first;
            QString col;
            for (int j = 0; j < m_filters.size(); ++j) if (m_filters.at(j).first == combo) col = m_filters.at(j).second;
            lines << QStringLiteral("var v%1 = String(%2.value);").arg(i).arg(combo);
            lines << QStringLiteral("if (v%1 !== \"\" && v%1 !== \"(All)\") parts.push(%2 + \" = '\" + v%1.replace(/'/g, \"''\") + \"'\");").arg(i).arg(jsStr(q(col)));
            handler(combo, QStringLiteral("changed"), QStringLiteral("value"), QObject::tr("Choosing a value in %1 shows only those rows.").arg(pretty(col)),
                    QStringLiteral("%1();").arg(fn));
        }
        lines << QStringLiteral("var where = parts.join(\" AND \");");
        foreach (const QString &g, m_gridNames) {
            bool ofTable = false;
            for (QHash<QString, QString>::const_iterator i = m_gridByTable.constBegin(); i != m_gridByTable.constEnd(); ++i)
                if (i.value() == g && i.key() == t.toLower()) ofTable = true;
            if (ofTable) lines << QStringLiteral("%1.setFilter(where);").arg(g);
        }
        foreach (const QueryTpl &qt, m_queries) {
            if (qt.table != t) continue;
            QString whereExpr = qt.baseWhere.isEmpty() ? QStringLiteral("(where ? \" WHERE \" + where : \"\")")
                                                       : QStringLiteral("\" WHERE (%1)\" + (where ? \" AND \" + where : \"\")").arg(QString(jsStr(qt.baseWhere)).mid(1, jsStr(qt.baseWhere).size() - 2));
            lines << QStringLiteral("%1.set(\"bindQuery\", %2 + %3%4);").arg(qt.widget, jsStr(qt.head), whereExpr,
                                                                                qt.tail.isEmpty() ? QString() : QStringLiteral(" + ") + jsStr(qt.tail));
        }
        QString f = QStringLiteral("// Narrows the views of %1 to the values chosen in the filters.\nfunction %2() {\n").arg(t, fn);
        foreach (const QString &l, lines) f += QStringLiteral("    ") + l + QLatin1Char('\n');
        f += QStringLiteral("}\n");
        m_functions << f;
    }
    // calculations
    if (!m_calcs.isEmpty()) {
        QString fn = QStringLiteral("calculate_%1").arg(m_formName);
        QString f = QStringLiteral("// Works out the calculated values from the boxes.\nfunction %1() {\n").arg(fn);
        foreach (const QString &c, m_calcs) foreach (const QString &l, c.split(QLatin1Char('\n'))) f += QStringLiteral("    ") + l + QLatin1Char('\n');
        f += QStringLiteral("}\n");
        m_functions << f;
        QStringList inputs = m_calcInputs.values();
        std::sort(inputs.begin(), inputs.end());
        foreach (const QString &w, inputs) handler(w, QStringLiteral("changed"), QStringLiteral("value"), QString(), QStringLiteral("%1();").arg(fn));
        handler(m_formName, QStringLiteral("load"), QString(), QObject::tr("When the form opens."), QStringLiteral("%1();").arg(fn));
    }
    if (m_functions.isEmpty()) return;
    m_out.code = QObject::tr("// Code of the form %1, written by the AI app designer.\n"
                             "// You can change it. Asking the AI designer to change this form writes this module again.\n\n").arg(m_formName)
                 + m_functions.join(QLatin1Char('\n'));
}

void Compiler::layout()
{
    int width = m_in.value(QLatin1String("width")).toInt(0);
    if (width <= 0) {
        width = 960;
        int kpis = 0;
        foreach (const Block &b, m_blocks) if (b.group == GInline && b.inlineKey == QLatin1String("kpi")) ++kpis;
        if (kpis >= 5) width = qMin(1200, kMargin * 2 + kpis * 200 + (kpis - 1) * 16);
    }
    width = qBound(480, width, 1800);
    m_out.form.width = width;
    const int W = width - 2 * kMargin;

    int y = kMargin;
    int fixedBottom = 0;
    foreach (const Block &b, m_blocks) if (b.group == GFixed) fixedBottom = qMax(fixedBottom, b.widgets.first().geometry.bottom() + 1);
    if (fixedBottom > 0) y = fixedBottom + 16;
    bool any = false;

    int i = 0;
    while (i < m_blocks.size()) {
        Block &b = m_blocks[i];
        if (b.group == GFixed) { ++i; continue; }
        if (any) y += kGap;
        any = true;
        if (b.group == GFull) {
            int x = kMargin;
            int h = 0;
            for (int k = 0; k < b.widgets.size(); ++k) {
                QRect g = b.widgets[k].geometry;
                if (k == b.stretch || b.stretch < 0) g.setWidth(b.stretch < 0 ? qMin(g.width(), W) : W);
                g.moveTo(x, y + g.y());
                b.widgets[k].geometry = g;
                h = qMax(h, g.bottom() + 1 - y);
            }
            y += h;
            ++i;
        } else if (b.group == GHalf) {
            const int hw = (W - 16) / 2;
            int h = 0;
            int col = 0;
            while (i < m_blocks.size() && m_blocks[i].group == GHalf) {
                Block &hb = m_blocks[i];
                if (col == 2) { y += h + 16; h = 0; col = 0; }
                QRect g = hb.widgets[0].geometry;
                g = QRect(kMargin + col * (hw + 16), y, hw, g.height());
                hb.widgets[0].geometry = g;
                h = qMax(h, g.height());
                ++col;
                ++i;
            }
            y += h;
        } else if (b.group == GFields) {
            int start = i;
            while (i < m_blocks.size() && m_blocks[i].group == GFields) ++i;
            const int n = i - start;
            const int cols = n > 6 ? 2 : 1;
            const int perCol = (n + cols - 1) / cols;
            const int colW = cols == 2 ? (W - 32) / 2 : qMin(W, 520);
            int capW = 0;
            for (int k = start; k < i; ++k) capW = qMax(capW, m_blocks[k].widgets[0].props.value(QStringLiteral("text")).toString().size() * 7 + 12);
            capW = qBound(80, capW, 200);
            int bottom = y;
            for (int c = 0; c < cols; ++c) {
                int yy = y;
                for (int r = 0; r < perCol; ++r) {
                    int k = start + c * perCol + r;
                    if (k >= i) break;
                    Block &fb = m_blocks[k];
                    int x = kMargin + c * (colW + 32);
                    WidgetItem &cap = fb.widgets[0];
                    WidgetItem &in = fb.widgets[1];
                    int h = fb.tall ? 64 : 28;
                    cap.geometry = QRect(x, yy + 4, capW, 22);
                    in.geometry = QRect(x + capW + 8, yy, qMax(120, colW - capW - 8), h);
                    if (in.type == QLatin1String("CheckBox") || in.type == QLatin1String("ToggleSwitch")) in.geometry.setWidth(qMin(140, in.geometry.width()));
                    if (in.type == QLatin1String("DateEdit") || in.type == QLatin1String("SpinBox") || in.type == QLatin1String("DoubleSpinBox"))
                        in.geometry.setWidth(qMin(180, in.geometry.width()));
                    yy += h + 8;
                }
                bottom = qMax(bottom, yy - 8);
            }
            y = bottom;
        } else {   // GInline: packed left to right, wrapping
            const QString key = b.inlineKey;
            int x = kMargin;
            int h = 0;
            const int gap = key == QLatin1String("kpi") || key == QLatin1String("gauge") ? 16 : 8;
            while (i < m_blocks.size() && m_blocks[i].group == GInline && m_blocks[i].inlineKey == key) {
                Block &ib = m_blocks[i];
                int bw = 0;
                foreach (const WidgetItem &w, ib.widgets) bw = qMax(bw, w.geometry.right() + 1);
                bw = qMin(bw, W);
                if (x > kMargin && x + bw > kMargin + W) { y += h + gap; x = kMargin; h = 0; }
                for (int k = 0; k < ib.widgets.size(); ++k) {
                    QRect g = ib.widgets[k].geometry;
                    if (g.width() > W) g.setWidth(W);
                    g.moveTo(x + g.x(), y + g.y());
                    ib.widgets[k].geometry = g;
                    h = qMax(h, g.bottom() + 1 - y);
                }
                x += bw + (key == QLatin1String("tools") ? 20 : gap);
                ++i;
            }
            y += h;
        }
    }
    int bottom = y;
    int right = 0;
    foreach (const Block &b, m_blocks) foreach (const WidgetItem &w, b.widgets) { bottom = qMax(bottom, w.geometry.bottom() + 1); right = qMax(right, w.geometry.right() + 1); }
    if (right + kMargin > m_out.form.width) m_out.form.width = qMin(4000, right + kMargin);
    m_out.form.height = qBound(320, bottom + kMargin, 4000);
    if (m_in.contains(QLatin1String("height"))) m_out.form.height = qMax(m_out.form.height, qBound(200, m_in.value(QLatin1String("height")).toInt(), 4000));
}

} // namespace

// ---------------------------------------------------------------- public API

QString closestName(const QString &typed, const QStringList &names, int *distance)
{
    const QString t = norm(typed);
    if (distance) *distance = -1;
    if (t.isEmpty()) return QString();
    foreach (const QString &n, names) if (norm(n) == t) { if (distance) *distance = 0; return n; }
    foreach (const QString &n, names) if (singular(norm(n)) == singular(t)) { if (distance) *distance = 0; return n; }
    QString best;
    int bestD = 1000;
    foreach (const QString &n, names) {
        const QString nn = norm(n);
        if (nn.isEmpty()) continue;
        int d = AiText::editDistance(singular(t), singular(nn));
        int allowed = t.size() <= 3 ? 0 : t.size() <= 5 ? 1 : t.size() <= 9 ? 2 : 3;
        // "price" for "Unit_Price", "custmer" for "Customer_Name": a word of the name
        if (d > allowed && t.size() >= 4) {
            if (nn.startsWith(t) || nn.endsWith(t)) d = 1 + (nn.size() - t.size()) / 4;
            else {
                QStringList parts = n.split(QRegularExpression(QStringLiteral("[^A-Za-z0-9]+|(?<=[a-z])(?=[A-Z])")), SGAB_SKIP_EMPTY);
                foreach (const QString &p, parts) {
                    const QString pn = norm(p);
                    if (pn.size() >= 4 && AiText::editDistance(singular(t), singular(pn)) <= (t.size() <= 5 ? 1 : 2)) { d = qMin(d, 2); }
                }
            }
            if (d > allowed + 1) continue;
        } else if (d > allowed) continue;
        if (d < bestD) { bestD = d; best = n; }
    }
    if (distance) *distance = best.isEmpty() ? -1 : bestD;
    return best;
}

QString widgetTypeFor(const QString &typed)
{
    const QString t = norm(typed);
    if (t.isEmpty()) return QString();
    const WidgetRegistry &reg = WidgetRegistry::instance();
    // words that people use for an older widget even though a newer one has that name
    if (t == QLatin1String("card")) return QStringLiteral("KpiCard");
    if (t == QLatin1String("spinner")) return QStringLiteral("SpinBox");
    foreach (const WidgetType &w, reg.types()) if (norm(w.id) == t || norm(w.displayName) == t) return w.id;
    static const char *alias[][2] = {
        // modern widgets
        {"tag", "Tags"}, {"chips", "Tags"}, {"chip", "Tags"}, {"pills", "Tags"}, {"filterchips", "Tags"}, {"taglist", "Tags"}, {"keywords", "Tags"},
        {"pill", "Badge"}, {"status", "Badge"}, {"statusbadge", "Badge"},
        {"profile", "Avatar"}, {"user", "Avatar"}, {"person", "Avatar"}, {"userpicture", "Avatar"},
        {"qr", "QrCode"}, {"qrcode", "QrCode"}, {"colorqr", "QrCode"}, {"colourqr", "QrCode"}, {"colorqrcode", "QrCode"}, {"colourqrcode", "QrCode"},
        {"qrscanner", "QrScanner"}, {"qrreader", "QrScanner"}, {"scanner", "QrScanner"}, {"scanqr", "QrScanner"}, {"qrcodescanner", "QrScanner"}, {"qrcodereader", "QrScanner"},
        {"camera", "QrScanner"},
        {"stars", "Rating"}, {"starrating", "Rating"}, {"score", "Rating"}, {"review", "Rating"},
        {"stepper", "Steps"}, {"wizard", "Steps"}, {"progresssteps", "Steps"}, {"stages", "Steps"}, {"pipeline", "Steps"},
        {"tabs", "TabBar"}, {"tab", "TabBar"}, {"segmented", "TabBar"}, {"segmentedcontrol", "TabBar"}, {"tabstrip", "TabBar"},
        {"faq", "Accordion"}, {"collapsible", "Accordion"}, {"expander", "Accordion"}, {"collapse", "Accordion"},
        {"banner", "Alert"}, {"notice", "Alert"}, {"notification", "Alert"}, {"callout", "Alert"}, {"message", "Alert"}, {"warning", "Alert"},
        {"ring", "ProgressRing"}, {"circularprogress", "ProgressRing"}, {"donut", "ProgressRing"}, {"progresscircle", "ProgressRing"}, {"percentring", "ProgressRing"},
        {"loading", "Spinner"}, {"loader", "Spinner"}, {"busy", "Spinner"}, {"busyindicator", "Spinner"}, {"activityindicator", "Spinner"},
        {"crumbs", "Breadcrumb"}, {"breadcrumbs", "Breadcrumb"}, {"path", "Breadcrumb"},
        {"color", "ColorPicker"}, {"colour", "ColorPicker"}, {"colourpicker", "ColorPicker"}, {"swatches", "ColorPicker"}, {"palette", "ColorPicker"},
        {"header", "AppBar"}, {"headerbar", "AppBar"}, {"navbar", "AppBar"}, {"topbar", "AppBar"}, {"titlebar", "AppBar"}, {"toolbar", "AppBar"},
        {"activity", "Timeline"}, {"history", "Timeline"}, {"feed", "Timeline"}, {"activityfeed", "Timeline"}, {"events", "Timeline"},
        {"cards", "CardList"}, {"cardlist", "CardList"}, {"peoplelist", "CardList"}, {"contactlist", "CardList"}, {"leaderboard", "CardList"}, {"ranking", "CardList"},
        {"container", "Card"}, {"section", "Card"}, {"tile", "Card"}, {"symbol", "Icon"}, {"glyph", "Icon"},
        {"textbox", "LineEdit"}, {"text", "LineEdit"}, {"textfield", "LineEdit"}, {"input", "LineEdit"}, {"entry", "LineEdit"}, {"edit", "LineEdit"}, {"lineedit", "LineEdit"},
        {"textarea", "TextEdit"}, {"memo", "TextEdit"}, {"multiline", "TextEdit"}, {"multilinetext", "TextEdit"}, {"richtext", "TextEdit"},
        {"number", "DoubleSpinBox"}, {"numeric", "DoubleSpinBox"}, {"decimal", "DoubleSpinBox"}, {"double", "DoubleSpinBox"}, {"float", "DoubleSpinBox"},
        {"money", "DoubleSpinBox"}, {"currency", "DoubleSpinBox"}, {"price", "DoubleSpinBox"}, {"amount", "DoubleSpinBox"},
        {"integer", "SpinBox"}, {"int", "SpinBox"}, {"spinner", "SpinBox"}, {"spin", "SpinBox"}, {"wholenumber", "SpinBox"}, {"quantity", "SpinBox"},
        {"check", "CheckBox"}, {"checkbox", "CheckBox"}, {"tick", "CheckBox"}, {"bool", "CheckBox"}, {"boolean", "CheckBox"}, {"yesno", "CheckBox"},
        {"toggle", "ToggleSwitch"}, {"switch", "ToggleSwitch"}, {"onoff", "ToggleSwitch"},
        {"radio", "RadioButton"}, {"option", "RadioButton"}, {"radiobutton", "RadioButton"},
        {"dropdown", "ComboBox"}, {"dropdownlist", "ComboBox"}, {"combo", "ComboBox"}, {"select", "ComboBox"}, {"choice", "ComboBox"}, {"picklist", "ComboBox"},
        {"listbox", "ListBox"}, {"list", "ListBox"},
        {"date", "DateEdit"}, {"datepicker", "DateEdit"}, {"calendar", "Calendar"}, {"time", "TimeEdit"}, {"timepicker", "TimeEdit"},
        {"datetime", "DateTimeEdit"}, {"timestamp", "DateTimeEdit"},
        {"grid", "DataGrid"}, {"table", "DataGrid"}, {"datatable", "DataGrid"}, {"tableview", "DataGrid"},
        {"btn", "Button"}, {"pushbutton", "Button"}, {"commandbutton", "Button"},
        {"label", "Label"}, {"caption", "Label"}, {"title", "Label"}, {"heading", "Label"},
        {"graph", "Chart"}, {"plot", "Chart"}, {"barchart", "Chart"}, {"piechart", "Chart"}, {"linechart", "Chart"},
        {"kpi", "KpiCard"}, {"card", "KpiCard"}, {"metric", "KpiCard"}, {"stat", "KpiCard"},
        {"search", "SearchBox"}, {"meter", "Gauge"}, {"progress", "ProgressBar"}, {"bar", "ProgressBar"},
        {"knob", "Dial"}, {"picture", "Image"}, {"photo", "Image"}, {"logo", "Image"}, {"frame", "GroupBox"}, {"group", "GroupBox"},
        {"box", "Panel"}, {"separator", "Line"}, {"divider", "Line"}, {"hr", "Line"}, {"link", "Hyperlink"}, {"url", "Hyperlink"},
        {"file", "FilePicker"}, {"filebrowser", "FilePicker"}, {"browse", "FilePicker"}, {"excel", "Spreadsheet"}, {"sheet", "Spreadsheet"},
        {"worksheet", "Spreadsheet"}, {"pivot", "PivotTable"}, {"crosstab", "PivotTable"}, {"tree", "TreeView"}, {"lcd", "LcdNumber"},
        {"console", "Console"}, {"output", "Console"}, {"navigator", "RecordNavigator"}, {"nav", "RecordNavigator"}, {"timer", "Timer"},
        {0, 0}};
    for (int i = 0; alias[i][0]; ++i) if (t == QLatin1String(alias[i][0])) return QLatin1String(alias[i][1]);
    QStringList cands;
    foreach (const WidgetType &w, reg.types()) cands << w.id << w.displayName;
    for (int i = 0; alias[i][0]; ++i) if (qstrlen(alias[i][0]) >= 5) cands << QLatin1String(alias[i][0]);
    QString c = closestName(t, cands);
    if (c.isEmpty()) return QString();
    foreach (const WidgetType &w, reg.types()) if (w.id == c || w.displayName == c) return w.id;
    for (int i = 0; alias[i][0]; ++i) if (c == QLatin1String(alias[i][0])) return QLatin1String(alias[i][1]);
    return QString();
}

QString identifier(const QString &text, const QString &fallback)
{
    QString out;
    bool up = true;
    foreach (const QChar c, text) {
        if (c.isLetterOrNumber() && c.unicode() < 128) {
            out += up ? c.toUpper() : c;
            up = false;
        } else {
            up = true;
        }
    }
    if (out.size() > 40) out = out.left(40);
    if (out.isEmpty()) return fallback;
    if (out.at(0).isDigit()) out.prepend(fallback.isEmpty() ? QStringLiteral("N") : fallback);
    return out;
}

QString moduleName(const QString &formName) { return QStringLiteral("AI_") + formName; }

QString specComment(const QJsonObject &spec)
{
    return QStringLiteral("// sgab-ai-spec: ") + QString::fromUtf8(QJsonDocument(spec).toJson(QJsonDocument::Compact));
}

QJsonObject specFromCode(const QString &code)
{
    int i = code.lastIndexOf(QLatin1String("sgab-ai-spec:"));
    if (i < 0) return QJsonObject();
    int start = code.indexOf(QLatin1Char('{'), i);
    int end = code.indexOf(QLatin1Char('\n'), i);
    if (end < 0) end = code.size();
    if (start < 0 || start > end) return QJsonObject();
    return QJsonDocument::fromJson(code.mid(start, end - start).trimmed().toUtf8()).object();
}

QJsonObject fromForm(const FormModel &form)
{
    QJsonObject spec;
    spec[QStringLiteral("title")] = form.title;
    spec[QStringLiteral("formName")] = form.name;
    spec[QStringLiteral("width")] = form.width;
    spec[QStringLiteral("height")] = form.height;
    if (!form.background.isEmpty()) spec[QStringLiteral("background")] = form.background;
    QJsonArray items;
    foreach (const WidgetItem &w, form.widgets) {
        QJsonObject it;
        it[QStringLiteral("kind")] = QStringLiteral("widget");
        it[QStringLiteral("type")] = w.type;
        it[QStringLiteral("name")] = w.name;
        it[QStringLiteral("x")] = w.geometry.x();
        it[QStringLiteral("y")] = w.geometry.y();
        it[QStringLiteral("w")] = w.geometry.width();
        it[QStringLiteral("h")] = w.geometry.height();
        QJsonObject props;
        const WidgetType *t = WidgetRegistry::instance().type(w.type);
        for (QVariantMap::const_iterator p = w.props.constBegin(); p != w.props.constEnd(); ++p) {
            const PropDef *pd = t ? t->prop(p.key()) : 0;
            if (pd && pd->def == p.value()) continue;
            if (pd && pd->def.isValid() && pd->def.toString() == p.value().toString() && pd->type != QLatin1String("list")) continue;
            if (!p.value().isValid() || (p.value().type() == QVariant::String && p.value().toString().isEmpty())) continue;
            props[p.key()] = QJsonValue::fromVariant(p.value());
        }
        if (!props.isEmpty()) it[QStringLiteral("props")] = props;
        items << it;
    }
    spec[QStringLiteral("items")] = items;
    return spec;
}

QJsonObject parse(const QString &textIn, QString *error)
{
    QString text = textIn;
    text.remove(QRegularExpression(QStringLiteral("<think>[\\s\\S]*?</think>")));
    int start = text.indexOf(QLatin1Char('{'));
    if (start < 0) { if (error) *error = QObject::tr("The answer has no JSON object."); return QJsonObject(); }
    // find the matching closing brace, skipping strings
    int depth = 0, end = -1;
    bool inStr = false, esc = false;
    QChar quote;
    for (int i = start; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (inStr) {
            if (esc) esc = false;
            else if (c == QLatin1Char('\\')) esc = true;
            else if (c == quote) inStr = false;
            continue;
        }
        if (c == QLatin1Char('"')) { inStr = true; quote = c; }
        else if (c == QLatin1Char('{')) ++depth;
        else if (c == QLatin1Char('}')) { if (--depth == 0) { end = i; break; } }
    }
    QString body = end > 0 ? text.mid(start, end - start + 1) : text.mid(start);
    QJsonParseError pe;
    QJsonDocument d = QJsonDocument::fromJson(body.toUtf8(), &pe);
    if (d.isObject()) return d.object();
    // repairs: comments, trailing commas, a cut-off answer
    QString fixed;
    inStr = false;
    esc = false;
    for (int i = 0; i < body.size(); ++i) {
        const QChar c = body.at(i);
        if (inStr) {
            fixed += c;
            if (esc) esc = false;
            else if (c == QLatin1Char('\\')) esc = true;
            else if (c == QLatin1Char('"')) inStr = false;
            continue;
        }
        if (c == QLatin1Char('"')) { inStr = true; fixed += c; continue; }
        if (c == QLatin1Char('/') && i + 1 < body.size() && body.at(i + 1) == QLatin1Char('/')) {
            while (i < body.size() && body.at(i) != QLatin1Char('\n')) ++i;
            continue;
        }
        fixed += c;
    }
    fixed.replace(QRegularExpression(QStringLiteral(",\\s*([}\\]])")), QStringLiteral("\\1"));
    d = QJsonDocument::fromJson(fixed.toUtf8(), &pe);
    if (d.isObject()) return d.object();
    if (end < 0) {
        // cut off: close what is open
        QString closing;
        QList<QChar> stack;
        inStr = false;
        esc = false;
        for (int i = 0; i < fixed.size(); ++i) {
            const QChar c = fixed.at(i);
            if (inStr) { if (esc) esc = false; else if (c == QLatin1Char('\\')) esc = true; else if (c == QLatin1Char('"')) inStr = false; continue; }
            if (c == QLatin1Char('"')) inStr = true;
            else if (c == QLatin1Char('{') || c == QLatin1Char('[')) stack << c;
            else if ((c == QLatin1Char('}') || c == QLatin1Char(']')) && !stack.isEmpty()) stack.removeLast();
        }
        QString t = fixed;
        if (inStr) t += QLatin1Char('"');
        t.replace(QRegularExpression(QStringLiteral(",\\s*$")), QString());
        // drop a dangling "key": without value
        t.replace(QRegularExpression(QStringLiteral(",?\\s*\"[^\"]*\"\\s*:\\s*$")), QString());
        while (!stack.isEmpty()) t += stack.takeLast() == QLatin1Char('{') ? QLatin1Char('}') : QLatin1Char(']');
        t.replace(QRegularExpression(QStringLiteral(",\\s*([}\\]])")), QStringLiteral("\\1"));
        d = QJsonDocument::fromJson(t.toUtf8(), &pe);
        if (d.isObject()) return d.object();
    }
    if (error) *error = QObject::tr("The answer is not valid JSON (%1).").arg(pe.errorString());
    return QJsonObject();
}

QJsonObject jsonSchema()
{
    auto s = [](const char *type) { QJsonObject o; o[QStringLiteral("type")] = QLatin1String(type); return o; };
    auto e = [](const QStringList &values) {
        QJsonObject o;
        o[QStringLiteral("type")] = QStringLiteral("string");
        o[QStringLiteral("enum")] = QJsonArray::fromStringList(values);
        return o;
    };
    QJsonObject strArr;
    strArr[QStringLiteral("type")] = QStringLiteral("array");
    strArr[QStringLiteral("items")] = s("string");

    QJsonObject ip;   // item properties
    ip[QStringLiteral("kind")] = e(QStringList() << "heading" << "text" << "field" << "fields" << "grid" << "search" << "filter" << "chart"
                                                  << "kpi" << "gauge" << "pivot" << "tree" << "navigator" << "button" << "calc" << "widget");
    ip[QStringLiteral("text")] = s("string");
    ip[QStringLiteral("title")] = s("string");
    ip[QStringLiteral("label")] = s("string");
    ip[QStringLiteral("table")] = s("string");
    ip[QStringLiteral("column")] = s("string");
    ip[QStringLiteral("columns")] = strArr;
    ip[QStringLiteral("required")] = s("boolean");
    ip[QStringLiteral("labelColumn")] = s("string");
    ip[QStringLiteral("valueColumn")] = s("string");
    ip[QStringLiteral("aggregate")] = e(QStringList() << "sum" << "avg" << "count" << "min" << "max");
    ip[QStringLiteral("chartType")] = e(QStringList() << "bar" << "hbar" << "line" << "area" << "pie");
    ip[QStringLiteral("filter")] = s("string");
    ip[QStringLiteral("action")] = e(QStringList() << "save" << "new" << "clear" << "delete" << "refresh" << "export" << "import" << "report"
                                                    << "showForm" << "quit" << "message" << "runMacro" << "custom");
    ip[QStringLiteral("arg")] = s("string");
    ip[QStringLiteral("expression")] = s("string");
    ip[QStringLiteral("type")] = s("string");
    ip[QStringLiteral("name")] = s("string");
    ip[QStringLiteral("code")] = s("string");
    ip[QStringLiteral("props")] = s("object");
    QJsonObject item = s("object");
    item[QStringLiteral("properties")] = ip;
    item[QStringLiteral("required")] = QJsonArray() << QStringLiteral("kind");
    item[QStringLiteral("additionalProperties")] = false;

    QJsonObject items;
    items[QStringLiteral("type")] = QStringLiteral("array");
    items[QStringLiteral("items")] = item;
    items[QStringLiteral("minItems")] = 1;
    items[QStringLiteral("maxItems")] = 40;

    QJsonObject p;
    p[QStringLiteral("message")] = s("string");
    p[QStringLiteral("title")] = s("string");
    p[QStringLiteral("table")] = s("string");
    p[QStringLiteral("mode")] = e(QStringList() << "add" << "edit" << "view");
    p[QStringLiteral("items")] = items;
    QJsonObject root = s("object");
    root[QStringLiteral("properties")] = p;
    root[QStringLiteral("required")] = QJsonArray() << QStringLiteral("message") << QStringLiteral("title") << QStringLiteral("mode") << QStringLiteral("items");
    root[QStringLiteral("additionalProperties")] = false;
    return root;
}

QString guide()
{
    return QStringLiteral(
        "You design one form of a desktop data app for a person who does not program. Answer ONLY with one JSON object:\n"
        "{\"message\": \"one short friendly sentence saying what you built or changed\", \"title\": \"form title\", "
        "\"table\": \"main table\", \"mode\": \"add|edit|view\", \"items\": [ ... ]}\n"
        "mode: add = empty boxes + Save button that adds a new record; edit = boxes show the current record and save edits; view = read only.\n"
        "Items, top to bottom (use ONLY real table and column names from the data below):\n"
        "- {\"kind\":\"heading\",\"text\":\"...\"}  big title text\n"
        "- {\"kind\":\"text\",\"text\":\"...\"}  a short explanation for the user\n"
        "- {\"kind\":\"field\",\"column\":\"Col\",\"label\":\"Shown name\",\"required\":true}  one input box for a column of the main table "
        "(the right kind of box is chosen from the column type)\n"
        "- {\"kind\":\"fields\",\"columns\":[\"A\",\"B\"]}  several boxes at once\n"
        "- {\"kind\":\"grid\",\"table\":\"T\",\"columns\":[...optional],\"filter\":\"optional SQL condition\"}  a table of records\n"
        "- {\"kind\":\"search\"}  a search box that filters the grid while typing\n"
        "- {\"kind\":\"filter\",\"column\":\"Region\"}  a drop-down that shows only rows with the chosen value (grid, cards and charts)\n"
        "- {\"kind\":\"chart\",\"table\":\"T\",\"labelColumn\":\"Region\",\"valueColumn\":\"Amount\",\"aggregate\":\"sum\",\"chartType\":\"bar|hbar|line|area|pie\",\"title\":\"...\"}\n"
        "- {\"kind\":\"kpi\",\"title\":\"Total sales\",\"table\":\"T\",\"valueColumn\":\"Amount\",\"aggregate\":\"sum|avg|count|min|max\",\"filter\":\"optional SQL condition\"}  a big number card\n"
        "- {\"kind\":\"gauge\", same as kpi}\n"
        "- {\"kind\":\"pivot\",\"labelColumn\":\"rows column\",\"columnField\":\"optional\",\"valueColumn\":\"...\",\"aggregate\":\"sum\"}\n"
        "- {\"kind\":\"tree\",\"columns\":[\"Region\",\"Sales_Rep\"]}\n"
        "- {\"kind\":\"assistant\"}  the offline AI data assistant for the app's users: it suggests analyses of the data (report, red flags, "
        "recommendations) and answers questions about it; add it when the user asks for AI, an assistant or a chatbot\n"
        "- {\"kind\":\"login\",\"title\":\"App name\"}  a sign-in screen (user name, hidden password, Sign in); the app then requires sign-in "
        "and passwords are stored as salted hashes. Make a form with only a heading and this item when the user asks for a login or sign-in page\n"
        "- {\"kind\":\"usermenu\"}  who is signed in, with Change password and Sign out (put it on the app's other forms)\n"
        "- {\"kind\":\"users\"}  user management for administrators: add users, reset passwords, roles, disable, unlock\n"
        "- {\"kind\":\"navigator\"}  first/previous/next/last/new/delete/save buttons for the main table\n"
        "- {\"kind\":\"calc\",\"label\":\"Total\",\"expression\":\"[Quantity] * [Unit_Price]\"}  a value worked out from boxes of this form\n"
        "- {\"kind\":\"button\",\"text\":\"Save\",\"action\":\"save|new|clear|delete|refresh|export|import|report|showForm|quit|message|runMacro|custom\","
        "\"arg\":\"form name, message text or macro name\",\"code\":\"JavaScript body, only for custom\"}\n"
        "- {\"kind\":\"widget\",\"type\":\"Slider\",\"name\":\"sldLevel\",\"props\":{...}}  any other widget: %1\n"
        "Rules: use the built-in actions instead of code whenever possible. Custom code is plain JavaScript (ES5: var, function, no arrow "
        "functions) using app.message(text), app.confirm(text), app.showForm(name), db.insert(table, {col: value}), db.scalar(sql, [params]), "
        "db.query(sql), widgetName.value, widgetName.text, gridName.selectedRow(), gridName.setFilter(sqlCondition).\n"
        "When the user asks to change the form, answer with the WHOLE updated form (all items), not only the change. Keep what they did not ask to change.\n"
        "The user may misspell words; map them to the closest real table and column names.")
        .arg([]() {
            QStringList t;
            foreach (const WidgetType &w, WidgetRegistry::instance().types()) t << w.id;
            return t.join(QStringLiteral(", "));
        }());
}

static const char *const kItemKeys[] = {"kind", "name", "type", "table", "column", "columns", "label", "text", "title", "labelColumn",
                                          "valueColumn", "columnField", "aggregate", "chartType", "size", "filter", "required", "expression",
                                          "action", "arg", "code", "props", 0};

QByteArray designerSchema()
{
    static QByteArray schema;
    if (!schema.isEmpty()) return schema;
    auto str = []() { QJsonObject o; o[QStringLiteral("type")] = QStringLiteral("string"); return o; };
    auto en = [](const char *const *v) {
        QJsonArray a;
        for (int i = 0; v[i]; ++i) a << QLatin1String(v[i]);
        QJsonObject o;
        o[QStringLiteral("type")] = QStringLiteral("string");
        o[QStringLiteral("enum")] = a;
        return o;
    };
    static const char *const kinds[] = {"heading", "text", "field", "fields", "grid", "search", "filter", "chart", "kpi", "gauge", "pivot",
                                        "tree", "navigator", "button", "calc", "widget", "assistant", "login", "usermenu", "users", 0};
    static const char *const aggs[] = {"sum", "avg", "count", "min", "max", 0};
    static const char *const charts[] = {"bar", "hbar", "line", "area", "pie", 0};
    static const char *const sizes[] = {"half", "full", 0};
    static const char *const actions[] = {"save", "new", "clear", "delete", "refresh", "export", "import", "report", "showForm", "quit",
                                          "message", "runMacro", "custom", 0};
    auto prop = [&](const QString &k) -> QJsonObject {
        if (k == QLatin1String("kind")) return en(kinds);
        if (k == QLatin1String("aggregate")) return en(aggs);
        if (k == QLatin1String("chartType")) return en(charts);
        if (k == QLatin1String("size")) return en(sizes);
        if (k == QLatin1String("action")) return en(actions);
        if (k == QLatin1String("required")) { QJsonObject o; o[QStringLiteral("type")] = QStringLiteral("boolean"); return o; }
        if (k == QLatin1String("props")) { QJsonObject o; o[QStringLiteral("type")] = QStringLiteral("object"); return o; }
        if (k == QLatin1String("columns")) { QJsonObject o; o[QStringLiteral("type")] = QStringLiteral("array"); o[QStringLiteral("items")] = str(); return o; }
        return str();
    };
    // written by hand: QJsonObject would sort the keys
    QByteArray items = "{\"type\":\"object\",\"properties\":{";
    for (int i = 0; kItemKeys[i]; ++i) {
        if (i) items += ',';
        items += '"' + QByteArray(kItemKeys[i]) + "\":" + QJsonDocument(prop(QLatin1String(kItemKeys[i]))).toJson(QJsonDocument::Compact);
    }
    items += "},\"required\":[\"kind\"],\"additionalProperties\":false}";
    schema = "{\"type\":\"object\",\"properties\":{\"title\":{\"type\":\"string\"},\"table\":{\"type\":\"string\"},\"mode\":"
             "{\"type\":\"string\",\"enum\":[\"add\",\"edit\",\"view\"]},\"items\":{\"type\":\"array\",\"minItems\":1,\"maxItems\":40,\"items\":" + items +
             "},\"message\":{\"type\":\"string\"}},\"required\":[\"title\",\"table\",\"mode\",\"items\",\"message\"],\"additionalProperties\":false}";
    return schema;
}

static QString jsonText(const QJsonValue &v)
{
    QJsonArray a;
    a << v;
    QByteArray t = QJsonDocument(a).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(t.mid(1, t.size() - 2));
}

QString canonical(const QJsonObject &spec)
{
    QStringList items;
    foreach (const QJsonValue &v, spec.value(QLatin1String("items")).toArray()) {
        const QJsonObject it = v.toObject();
        QStringList kv;
        for (int i = 0; kItemKeys[i]; ++i) {
            const QString k = QLatin1String(kItemKeys[i]);
            QJsonValue x = it.value(k);
            if (x.isUndefined() || x.isNull()) continue;
            if (k == QLatin1String("columns") && !x.isArray()) continue;
            if (k == QLatin1String("required") && !x.isBool()) continue;
            if (k == QLatin1String("props") && !x.isObject()) continue;
            if (k != QLatin1String("columns") && k != QLatin1String("required") && k != QLatin1String("props")) {
                if (!x.isString()) x = x.toVariant().toString();
                if (x.toString().isEmpty() && k != QLatin1String("kind")) continue;
            }
            kv << QStringLiteral("\"%1\":%2").arg(k, jsonText(x));
        }
        items << QLatin1Char('{') + kv.join(QLatin1Char(',')) + QLatin1Char('}');
    }
    auto s = [&](const char *k) { return jsonText(QJsonValue(spec.value(QLatin1String(k)).toVariant().toString())); };
    return QStringLiteral("{\"title\":%1,\"table\":%2,\"mode\":%3,\"items\":[%4],\"message\":%5}")
        .arg(s("title"), s("table"), s("mode"), items.join(QLatin1Char(',')), s("message"));
}

} // namespace AppSpec

AppSpec::Compiled AppSpec::compile(const QJsonObject &spec, Database *db, const Project &project, const QString &replacingForm)
{
    Compiler c(spec, db, project, replacingForm);
    Compiled out = c.run();
    if (!out.ok) return out;
    if (out.code.isEmpty())
        out.code = QObject::tr("// Form %1, made by the AI app designer. It needs no code: its widgets work by themselves.\n").arg(out.form.name);
    out.code += QLatin1Char('\n') + specComment(out.spec) + QLatin1Char('\n');
    return out;
}
