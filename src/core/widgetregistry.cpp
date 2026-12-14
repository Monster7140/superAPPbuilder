#include "widgetregistry.h"
#include <QPainter>
#include <QPixmap>

const PropDef *WidgetType::prop(const QString &name) const
{
    for (int i = 0; i < props.size(); ++i) if (props.at(i).name == name) return &props.at(i);
    return 0;
}

QVariantMap WidgetType::defaults() const
{
    QVariantMap m;
    foreach (const PropDef &p, props) if (p.def.isValid()) m.insert(p.name, p.def);
    return m;
}

namespace {

PropDef P(const char *name, const char *type, const QVariant &def = QVariant(), const char *group = "Properties",
          const char *tip = "", const QStringList &options = QStringList())
{
    PropDef p;
    p.name = QLatin1String(name);
    p.type = QLatin1String(type);
    p.def = def;
    p.group = QLatin1String(group);
    p.tip = QString::fromUtf8(tip);
    p.options = options;
    return p;
}

PropDef E(const char *name, const QStringList &options, const char *def, const char *group = "Properties", const char *tip = "")
{
    return P(name, "enum", QLatin1String(def), group, tip, options);
}

QList<PropDef> bindField()
{
    return QList<PropDef>()
        << P("bindTable", "table", QString(), "Data binding", "Table whose current record this field shows and edits")
        << P("bindColumn", "column", QString(), "Data binding", "Column of the bound table");
}

QList<PropDef> common()
{
    return QList<PropDef>()
        << P("enabled", "bool", true, "Appearance")
        << P("visible", "bool", true, "Appearance")
        << P("toolTip", "string", QString(), "Appearance")
        << P("fontSize", "int", 0, "Appearance", "0 = default size")
        << P("bold", "bool", false, "Appearance")
        << P("textColor", "color", QString(), "Appearance")
        << P("background", "color", QString(), "Appearance")
        << P("styleSheet", "text", QString(), "Appearance", "Optional Qt style sheet, e.g. border-radius: 6px;");
}

WidgetType T(const char *id, const char *name, const char *cat, const char *glyph, const char *desc, QSize size,
             const QList<PropDef> &props, const QStringList &events)
{
    WidgetType t;
    t.id = QLatin1String(id);
    t.displayName = QLatin1String(name);
    t.category = QLatin1String(cat);
    t.glyph = QString::fromUtf8(glyph);
    t.description = QLatin1String(desc);
    t.defaultSize = size;
    t.props = props + common();
    t.events = events;
    return t;
}

} // namespace

WidgetRegistry::WidgetRegistry()
{
    const QStringList align = QStringList() << "left" << "center" << "right";
    const QStringList orient = QStringList() << "horizontal" << "vertical";
    const char *in = "Input";
    const char *basic = "Basic";
    const char *layout = "Layout";
    const char *data = "Data";
    const char *excel = "Excel & Reports";

    m_types
        << T("Label", "Label", basic, "A", "Static or data-bound text", QSize(120, 24),
             QList<PropDef>() << P("text", "string", QStringLiteral("Label"))
                              << E("alignment", align, "left") << P("wordWrap", "bool", false)
                              << bindField()
                              << P("bindQuery", "sql", QString(), "Data binding", "SQL returning one value, e.g. SELECT SUM(amount) FROM sales")
                              << P("format", "string", QStringLiteral("{0}"), "Data binding", "Display format; {0} is replaced by the value"),
             QStringList() << "clicked")
        << T("Button", "Button", basic, "▭", "Push button with optional built-in action", QSize(110, 32),
             QList<PropDef>() << P("text", "string", QStringLiteral("Button"))
                              << E("action", QStringList() << "none" << "refresh" << "report" << "showForm" << "exportAll" << "runMacro" << "rebuildSheets" << "quit", "none",
                                   "Properties", "Built-in action run before the clicked event")
                              << P("actionArg", "string", QString(), "Properties", "Form name for showForm, or macro (Sub) name for runMacro"),
             QStringList() << "clicked")
        << T("LineEdit", "Text Box", in, "ab", "Single-line text input", QSize(160, 28),
             QList<PropDef>() << P("text", "string", QString()) << P("placeholder", "string", QString())
                              << P("readOnly", "bool", false) << P("password", "bool", false) << bindField(),
             QStringList() << "changed" << "entered")
        << T("TextEdit", "Multi-line Text", in, "¶", "Multi-line text input", QSize(220, 90),
             QList<PropDef>() << P("text", "text", QString()) << P("readOnly", "bool", false) << bindField(),
             QStringList() << "changed")
        << T("SpinBox", "Integer Box", in, "12", "Whole-number input", QSize(100, 28),
             QList<PropDef>() << P("value", "int", 0) << P("minimum", "int", 0) << P("maximum", "int", 1000000) << bindField(),
             QStringList() << "changed")
        << T("DoubleSpinBox", "Number Box", in, "1.5", "Decimal-number input", QSize(110, 28),
             QList<PropDef>() << P("value", "double", 0.0) << P("minimum", "double", -1e9) << P("maximum", "double", 1e12)
                              << P("decimals", "int", 2) << P("prefix", "string", QString()) << P("suffix", "string", QString()) << bindField(),
             QStringList() << "changed")
        << T("CheckBox", "Check Box", in, "☑", "Yes/no option", QSize(130, 24),
             QList<PropDef>() << P("text", "string", QStringLiteral("Check")) << P("checked", "bool", false) << bindField(),
             QStringList() << "changed")
        << T("RadioButton", "Option Button", in, "◉", "One-of-many option", QSize(130, 24),
             QList<PropDef>() << P("text", "string", QStringLiteral("Option")) << P("checked", "bool", false),
             QStringList() << "changed")
        << T("ComboBox", "Drop-down List", in, "▾", "Drop-down list; items can come from the database", QSize(160, 28),
             QList<PropDef>() << P("items", "list", QStringList()) << P("editable", "bool", false)
                              << P("addAllItem", "bool", false, "Properties", "Adds '(All)' as first item, handy for filters")
                              << P("itemsTable", "table", QString(), "Data binding", "Fill items with DISTINCT values of a column")
                              << P("itemsColumn", "column", QString(), "Data binding")
                              << P("itemsQuery", "sql", QString(), "Data binding", "Or fill items from the first column of a query")
                              << bindField(),
             QStringList() << "changed")
        << T("ListBox", "List Box", in, "☰", "List of items", QSize(160, 120),
             QList<PropDef>() << P("items", "list", QStringList())
                              << P("itemsTable", "table", QString(), "Data binding") << P("itemsColumn", "column", QString(), "Data binding")
                              << P("itemsQuery", "sql", QString(), "Data binding"),
             QStringList() << "selected")
        << T("DateEdit", "Date Picker", in, "▦", "Date input with calendar popup", QSize(130, 28),
             QList<PropDef>() << P("date", "string", QString(), "Properties", "yyyy-MM-dd; empty = today")
                              << P("displayFormat", "string", QStringLiteral("yyyy-MM-dd")) << bindField(),
             QStringList() << "changed")
        << T("Calendar", "Calendar", in, "▤", "Month calendar", QSize(260, 190),
             QList<PropDef>() << bindField(), QStringList() << "changed")
        << T("Slider", "Slider", in, "═", "Slider", QSize(160, 24),
             QList<PropDef>() << P("value", "int", 0) << P("minimum", "int", 0) << P("maximum", "int", 100) << E("orientation", orient, "horizontal"),
             QStringList() << "changed")
        << T("ProgressBar", "Progress Bar", basic, "▇", "Progress / gauge, can show a query value", QSize(180, 22),
             QList<PropDef>() << P("value", "int", 30) << P("minimum", "int", 0) << P("maximum", "int", 100)
                              << P("bindQuery", "sql", QString(), "Data binding"),
             QStringList())
        << T("GroupBox", "Group Box", layout, "▢", "Titled frame for grouping widgets", QSize(240, 160),
             QList<PropDef>() << P("title", "string", QStringLiteral("Group")), QStringList())
        << T("Panel", "Panel", layout, "□", "Colored panel / card background", QSize(240, 160),
             QList<PropDef>() << E("frame", QStringList() << "box" << "flat" << "none", "box") << P("radius", "int", 6), QStringList())
        << T("Line", "Line", layout, "—", "Separator line", QSize(200, 8),
             QList<PropDef>() << E("orientation", orient, "horizontal"), QStringList())
        << T("Image", "Image", basic, "◐", "Picture from a file", QSize(120, 90),
             QList<PropDef>() << P("path", "file", QString()) << P("scaled", "bool", true), QStringList() << "clicked")
        << T("DataGrid", "Data Grid", data, "▦", "Editable table bound to a database table or query", QSize(420, 220),
             QList<PropDef>() << P("bindTable", "table", QString(), "Data binding", "Editable table")
                              << P("bindQuery", "sql", QString(), "Data binding", "Or a read-only query")
                              << P("filter", "string", QString(), "Data binding", "SQL WHERE clause, e.g. region = 'North'")
                              << P("editable", "bool", true) << P("showId", "bool", false) << P("alternatingRows", "bool", true)
                              << P("sortable", "bool", true),
             QStringList() << "selected" << "edited")
        << T("RecordNavigator", "Record Navigator", data, "⇆", "First/previous/next/last/new/delete/save for a table", QSize(380, 34),
             QList<PropDef>() << P("bindTable", "table", QString(), "Data binding") << P("showEditButtons", "bool", true),
             QStringList() << "moved")
        << T("Chart", "Chart", data, "▁▃▅", "Bar / line / pie / area chart from a query or table", QSize(360, 240),
             QList<PropDef>() << E("chartType", QStringList() << "bar" << "hbar" << "line" << "area" << "pie", "bar")
                              << P("title", "string", QStringLiteral("Chart"))
                              << P("bindQuery", "sql", QString(), "Data binding", "Query returning label, value [, value2...]")
                              << P("bindTable", "table", QString(), "Data binding")
                              << P("labelColumn", "column", QString(), "Data binding")
                              << P("valueColumn", "column", QString(), "Data binding")
                              << E("aggregate", QStringList() << "sum" << "avg" << "count" << "min" << "max" << "none", "sum", "Data binding")
                              << P("limit", "int", 12, "Data binding") << P("showValues", "bool", true),
             QStringList() << "clicked")
        << T("AiAssistant", "AI Assistant", data, "✦", "Offline AI data assistant for the app's users: suggests analyses of this app's data "
             "(analysis report, red flags, critical issues, recommendations, top / bottom performers, trends) and answers questions about it; "
             "refuses anything else", QSize(480, 560),
             QList<PropDef>() << P("title", "string", QStringLiteral("AI data assistant"))
                              << P("dataTables", "string", QString(), "Data binding",
                                   "Comma-separated tables the assistant may use; empty = the tables this app's forms use")
                              << P("showResultTable", "bool", true, "Properties", "Show the rows behind each answer under the chat"),
             QStringList())
        << T("KpiCard", "KPI Card", data, "★", "Big number card (total, count, average...)", QSize(180, 90),
             QList<PropDef>() << P("title", "string", QStringLiteral("Total")) << P("value", "string", QStringLiteral("0"))
                              << P("bindQuery", "sql", QString(), "Data binding", "SQL returning one value")
                              << P("prefix", "string", QString()) << P("suffix", "string", QString()) << P("decimals", "int", 0)
                              << P("accent", "color", QStringLiteral("#2E86DE")),
             QStringList() << "clicked")
        << T("SearchBox", "Search Box", data, "⌕", "Live filter for a Data Grid", QSize(200, 28),
             QList<PropDef>() << P("placeholder", "string", QStringLiteral("Search..."))
                              << P("targetGrid", "widget", QString(), "Data binding", "Name of the Data Grid to filter")
                              << P("searchColumns", "string", QString(), "Data binding", "Comma-separated columns; empty = all text columns"),
             QStringList() << "changed")
        << T("ExcelImport", "Excel Import Button", excel, "X↓", "Imports .xlsx/.csv (all or chosen sheets) into SQLite", QSize(150, 32),
             QList<PropDef>() << P("text", "string", QStringLiteral("Import Excel..."))
                              << E("mode", QStringList() << "replace" << "append", "replace")
                              << P("filePath", "file", QString(), "Properties", "Fixed file; empty = ask the user")
                              << P("sheets", "string", QString(), "Properties", "Comma-separated sheet names; empty = all")
                              << P("tablePrefix", "string", QString()),
             QStringList() << "clicked" << "imported")
        << T("ExcelExport", "Excel Export Button", excel, "X↑", "Exports tables or a query to .xlsx/.csv", QSize(150, 32),
             QList<PropDef>() << P("text", "string", QStringLiteral("Export to Excel..."))
                              << P("sourceTables", "string", QString(), "Properties", "Comma-separated tables; empty = all")
                              << P("sourceQuery", "sql", QString(), "Properties", "Or export a query result")
                              << P("filePath", "file", QString(), "Properties", "Fixed file; empty = ask the user"),
             QStringList() << "clicked" << "exported")
        << T("ReportButton", "Report Button", excel, "☷", "Opens an analysis report with statistics, charts and recommendations", QSize(150, 32),
             QList<PropDef>() << P("text", "string", QStringLiteral("Analysis Report"))
                              << P("title", "string", QStringLiteral("Data Analysis Report"))
                              << P("reportTables", "string", QString(), "Properties", "Comma-separated tables; empty = all")
                              << P("includeCharts", "bool", true),
             QStringList() << "clicked")
        << T("ReportView", "Report View", excel, "≣", "Shows HTML reports produced by scripts", QSize(360, 240),
             QList<PropDef>() << P("html", "text", QString()), QStringList())
        << T("Console", "Output Console", excel, ">_", "Shows print() output of scripts", QSize(360, 140),
             QList<PropDef>(), QStringList())
        << T("Timer", "Timer", basic, "⏱", "Fires a timeout event periodically (invisible at run time)", QSize(80, 40),
             QList<PropDef>() << P("interval", "int", 1000, "Properties", "Milliseconds") << P("running", "bool", false, "Properties", "Start automatically"),
             QStringList() << "timeout")
        << T("Spreadsheet", "Spreadsheet (Excel)", excel, "⊞", "Shows Excel workbooks directly: every tab of one or many .xlsx/.csv files, merged cells, editable, savable", QSize(520, 280),
             QList<PropDef>() << P("filePath", "files", QString(), "Properties", "One or more .xlsx/.xlsm/.csv files separated by ; (relative paths are next to the project)")
                              << P("sheet", "string", QString(), "Properties", "Comma-separated sheet names to show; empty = every tab")
                              << P("editable", "bool", true) << P("showTabs", "bool", true)
                              << P("bindTable", "table", QString(), "Data binding", "Or show a database table as a sheet"),
             QStringList() << "changed" << "selected" << "sheetChanged")
        << T("PivotTable", "Pivot Table", data, "⊡", "Cross-tab: rows x columns with sum/avg/count/min/max and totals", QSize(420, 220),
             QList<PropDef>() << P("bindTable", "table", QString(), "Data binding")
                              << P("rowField", "column", QString(), "Data binding", "Values become rows")
                              << P("columnField", "column", QString(), "Data binding", "Values become columns (empty = one value column)")
                              << P("valueField", "column", QString(), "Data binding", "Column to aggregate (empty = count rows)")
                              << E("aggregate", QStringList() << "sum" << "avg" << "count" << "min" << "max", "sum", "Data binding")
                              << P("filter", "string", QString(), "Data binding", "SQL WHERE clause")
                              << P("showTotals", "bool", true) << P("decimals", "int", 0),
             QStringList() << "selected")
        << T("TreeView", "Tree View", data, "⑂", "Hierarchy grouped by columns (e.g. Region > Rep) or from 'A/B/C' items", QSize(240, 220),
             QList<PropDef>() << P("items", "list", QStringList(), "Properties", "Paths such as Europe/France/Paris")
                              << P("bindTable", "table", QString(), "Data binding")
                              << P("groupColumns", "string", QString(), "Data binding", "Comma-separated columns, e.g. region, rep")
                              << P("valueField", "column", QString(), "Data binding", "Summed per node (empty = row count)")
                              << P("filter", "string", QString(), "Data binding") << P("showCounts", "bool", true),
             QStringList() << "selected")
        << T("Gauge", "Gauge", data, "◔", "Dial gauge for a value or a query (e.g. % of target)", QSize(200, 140),
             QList<PropDef>() << P("title", "string", QStringLiteral("Gauge")) << P("value", "double", 0.0)
                              << P("minimum", "double", 0.0) << P("maximum", "double", 100.0) << P("suffix", "string", QString())
                              << P("decimals", "int", 0) << P("accent", "color", QStringLiteral("#2E86DE"))
                              << P("bindQuery", "sql", QString(), "Data binding", "SQL returning one value"),
             QStringList() << "clicked")
        << T("LcdNumber", "LCD Number", basic, "88", "Digital number display (value or query)", QSize(140, 50),
             QList<PropDef>() << P("value", "double", 0.0) << P("digits", "int", 8)
                              << P("bindQuery", "sql", QString(), "Data binding", "SQL returning one value"),
             QStringList())
        << T("Dial", "Dial", in, "◴", "Rotary knob", QSize(90, 90),
             QList<PropDef>() << P("value", "int", 0) << P("minimum", "int", 0) << P("maximum", "int", 100) << P("notches", "bool", true) << bindField(),
             QStringList() << "changed")
        << T("TimeEdit", "Time Picker", in, "◷", "Time input (HH:mm:ss)", QSize(110, 28),
             QList<PropDef>() << P("value", "string", QString()) << P("format", "string", QStringLiteral("HH:mm")) << bindField(),
             QStringList() << "changed")
        << T("DateTimeEdit", "Date-Time Picker", in, "▦◷", "Date and time input", QSize(170, 28),
             QList<PropDef>() << P("value", "string", QString()) << P("format", "string", QStringLiteral("yyyy-MM-dd HH:mm")) << bindField(),
             QStringList() << "changed")
        << T("ToggleSwitch", "Toggle Switch", in, "◐●", "On/off switch", QSize(140, 26),
             QList<PropDef>() << P("text", "string", QStringLiteral("On")) << P("checked", "bool", false) << bindField(),
             QStringList() << "changed")
        << T("FilePicker", "File Picker", in, "📂", "Path box with Browse button (files, many files, folder or save-as)", QSize(260, 28),
             QList<PropDef>() << P("text", "string", QString(), "Properties", "Path(s); several files are separated by ;")
                              << E("mode", QStringList() << "open" << "openMany" << "save" << "folder", "open")
                              << P("filter", "string", QString(), "Properties", "e.g. Excel (*.xlsx *.csv)")
                              << P("placeholder", "string", QStringLiteral("Choose a file...")) << P("buttonText", "string", QStringLiteral("...")),
             QStringList() << "changed" << "picked")
        << T("Hyperlink", "Hyperlink", basic, "🔗", "Clickable link to a web page, file or folder", QSize(140, 24),
             QList<PropDef>() << P("text", "string", QStringLiteral("Open link")) << P("url", "string", QString())
                              << P("openUrl", "bool", true, "Properties", "Open the url when clicked (in addition to the clicked event)"),
             QStringList() << "clicked");
}

const WidgetRegistry &WidgetRegistry::instance()
{
    static WidgetRegistry reg;
    return reg;
}

const WidgetType *WidgetRegistry::type(const QString &id) const
{
    for (int i = 0; i < m_types.size(); ++i) if (m_types.at(i).id == id) return &m_types.at(i);
    return 0;
}

QStringList WidgetRegistry::categories() const
{
    QStringList c;
    foreach (const WidgetType &t, m_types) if (!c.contains(t.category)) c << t.category;
    return c;
}

QIcon WidgetRegistry::icon(const WidgetType &t)
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QColor c = t.category == QLatin1String("Data") ? QColor("#2E86DE")
             : t.category.startsWith(QLatin1String("Excel")) ? QColor("#1E8449")
             : t.category == QLatin1String("Input") ? QColor("#8E44AD")
             : t.category == QLatin1String("Layout") ? QColor("#7F8C8D") : QColor("#D35400");
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawRoundedRect(QRectF(1, 1, 30, 30), 6, 6);
    p.setPen(Qt::white);
    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(t.glyph.size() > 2 ? 10 : 15);
    p.setFont(f);
    p.drawText(QRect(0, 0, 32, 32), Qt::AlignCenter, t.glyph);
    return QIcon(pm);
}
