#include "widgetregistry.h"
#include "iconset.h"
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


// Modern UI widgets (modernwidgets.h): chips, badges, cards, avatars, rating, steps, tabs...
QList<WidgetType> modernTypes()
{
    const char *display = "Display";
    const char *nav = "Navigation";
    const char *in = "Input";
    const char *layout = "Layout";
    const char *data = "Data";
    const QStringList variants = QStringList() << "primary" << "success" << "warning" << "danger" << "info" << "neutral" << "purple" << "pink";
    const QStringList align = QStringList() << "left" << "center" << "right";
    QList<PropDef> items = QList<PropDef>()
        << P("itemsTable", "table", QString(), "Data binding", "Fill with DISTINCT values of a column")
        << P("itemsColumn", "column", QString(), "Data binding")
        << P("itemsQuery", "sql", QString(), "Data binding", "Or fill from the first column of a query");
    QList<WidgetType> t;
    t << T("Tags", "Tags / Chips", display, "#", "Rounded tags; can be selected like filter chips, removed, or added by typing", QSize(300, 32),
           QList<PropDef>() << P("items", "list", QStringList() << "Design" << "Sales" << "Urgent")
                            << E("selectable", QStringList() << "none" << "single" << "multi", "none", "Properties", "single / multi = filter chips the user can select")
                            << P("selected", "list", QStringList(), "Properties", "Chips selected at start")
                            << P("removable", "bool", false, "Properties", "Show an x on each chip")
                            << P("editable", "bool", false, "Properties", "Show a box to add tags (Enter)")
                            << P("placeholder", "string", QStringLiteral("Add tag..."))
                            << E("chipStyle", QStringList() << "soft" << "outline" << "filled", "soft")
                            << P("accent", "color", QStringLiteral("#2F6BED")) << items << bindField(),
           QStringList() << "changed" << "clicked" << "removed" << "added")
      << T("Badge", "Badge", display, "●", "Small status pill such as Paid, Overdue or 3 new; can show a query value", QSize(90, 24),
           QList<PropDef>() << P("text", "string", QStringLiteral("New"))
                            << E("variant", variants, "primary")
                            << E("badgeStyle", QStringList() << "soft" << "filled" << "outline" << "dot", "soft")
                            << P("icon", "icon", QString()) << E("alignment", align, "left")
                            << P("accent", "color", QString(), "Properties", "Overrides the variant colour")
                            << P("bindQuery", "sql", QString(), "Data binding", "SQL returning one value")
                            << P("format", "string", QStringLiteral("{0}"), "Data binding", "{0} is replaced by the value"),
           QStringList() << "clicked")
      << T("Avatar", "Avatar", display, "◯", "Round picture or initials of a person, with an optional online status", QSize(48, 48),
           QList<PropDef>() << P("text", "string", QStringLiteral("Alex Morgan"), "Properties", "Name; its initials are shown when there is no image")
                            << P("subtitle", "string", QString(), "Properties", "Shown under the name when showName is on")
                            << P("imagePath", "file", QString()) << E("shape", QStringList() << "circle" << "rounded" << "square", "circle")
                            << E("status", QStringList() << "none" << "online" << "away" << "busy" << "offline", "none")
                            << P("showName", "bool", false, "Properties", "Show the name next to the picture (make the widget wider)")
                            << P("accent", "color", QString(), "Properties", "Empty = a colour chosen from the name")
                            << bindField(),
           QStringList() << "clicked")
      << T("Icon", "Icon", display, "✦", "A line icon from the built-in set of 400 (Lucide), any colour and size", QSize(32, 32),
           QList<PropDef>() << P("icon", "icon", QStringLiteral("star")) << P("accent", "color", QStringLiteral("#2F6BED"), "Properties", "Icon colour")
                            << E("tile", QStringList() << "none" << "soft" << "solid" << "circle", "none", "Properties", "Draw the icon on a tinted tile")
                            << P("strokeWidth", "double", 2.0),
           QStringList() << "clicked")
      << T("Alert", "Alert", display, "!", "Message box for info, success, warning or error, optionally closable", QSize(360, 64),
           QList<PropDef>() << P("title", "string", QStringLiteral("Heads up")) << P("text", "text", QStringLiteral("Something worth knowing."))
                            << E("variant", QStringList() << "info" << "success" << "warning" << "danger" << "primary" << "neutral", "info")
                            << E("alertStyle", QStringList() << "soft" << "filled" << "outline" << "accentBar", "soft")
                            << P("closable", "bool", false) << P("icon", "icon", QString(), "Properties", "Empty = icon of the variant"),
           QStringList() << "clicked" << "closed")
      << T("ProgressRing", "Progress Ring", display, "◕", "Circular progress with the value in the middle; can show a query value", QSize(120, 120),
           QList<PropDef>() << P("value", "double", 65.0) << P("minimum", "double", 0.0) << P("maximum", "double", 100.0)
                            << P("title", "string", QString()) << P("showPercent", "bool", true, "Properties", "Show % of the range; off = the value itself")
                            << P("suffix", "string", QString()) << P("decimals", "int", 0) << P("thickness", "int", 10)
                            << P("accent", "color", QStringLiteral("#2F6BED"))
                            << P("bindQuery", "sql", QString(), "Data binding", "SQL returning one value"),
           QStringList() << "clicked")
      << T("QrCode", "QR Code", display, "▦", "Shows a text, a field or a query value as a QR code: black and white, coloured, or three layers of colour", QSize(180, 180),
           QList<PropDef>() << P("text", "text", QStringLiteral("https://example.com"), "Properties", "What the code holds: a link, a number, any text")
                            << E("colorMode", QStringList() << "blackWhite" << "color" << "layers", "blackWhite", "Properties",
                                 "blackWhite and color are read by every phone. layers prints three codes on top of each other (cyan, magenta, yellow): "
                                 "three times the text in the same space, read only by the QR Scanner of these apps")
                            << P("codeColor", "color", QStringLiteral("#1E3A8A"), "Properties", "Colour of the code (colorMode = color)")
                            << P("codeColor2", "color", QString(), "Properties", "The code fades to this colour (colorMode = color); empty = one colour")
                            << P("eyeColor", "color", QString(), "Properties", "Colour of the three corner squares (colorMode = color); empty = like the code")
                            << P("backColor", "color", QStringLiteral("#FFFFFF"), "Properties", "Colour behind the code (colorMode = color); keep it much lighter than the code")
                            << E("shape", QStringList() << "square" << "rounded" << "dots", "square")
                            << P("logo", "file", QString(), "Properties", "A picture in the middle of the code")
                            << E("level", QStringList() << "auto" << "L" << "M" << "Q" << "H", "auto", "Properties",
                                 "How much of the code may be dirty or covered: L 7%, M 15%, Q 25%, H 30%. auto = as much as fits")
                            << P("caption", "string", QString(), "Properties", "A line under the code; {0} is replaced by the text")
                            << bindField()
                            << P("bindQuery", "sql", QString(), "Data binding", "SQL returning one value")
                            << P("format", "string", QStringLiteral("{0}"), "Data binding", "What to put around the value, e.g. https://shop.example/item/{0}"),
           QStringList() << "clicked")
      << T("Spinner", "Busy Indicator", display, "◌", "Animated spinner shown while something is working", QSize(36, 36),
           QList<PropDef>() << P("running", "bool", true) << P("text", "string", QString(), "Properties", "Optional text beside the spinner")
                            << P("accent", "color", QStringLiteral("#2F6BED")),
           QStringList())
      << T("Timeline", "Timeline", display, "┆", "Vertical list of events: title, time and text; items or a query", QSize(300, 200),
           QList<PropDef>() << P("items", "list", QStringList() << "Order placed|09:12|Order 1042 by Alex" << "Paid|09:20|Card payment" << "Shipped|14:05|DHL 7781")
                            << P("accent", "color", QStringLiteral("#2F6BED"))
                            << P("bindQuery", "sql", QString(), "Data binding", "Query returning title, time, text"),
           QStringList() << "clicked")
      << T("Card", "Card", layout, "▣", "Rounded surface with shadow, icon, title, subtitle and text; put widgets on top of it", QSize(280, 160),
           QList<PropDef>() << P("title", "string", QStringLiteral("Card title")) << P("subtitle", "string", QStringLiteral("Subtitle"))
                            << P("text", "text", QString(), "Properties", "Body text") << P("icon", "icon", QString())
                            << P("elevation", "int", 1, "Properties", "Shadow depth 0-4") << P("radius", "int", 12)
                            << E("headerStyle", QStringList() << "none" << "accentBar" << "tinted" << "banner", "none")
                            << P("accent", "color", QStringLiteral("#2F6BED")),
           QStringList() << "clicked")
      << T("AppBar", "App Bar", nav, "▬", "Coloured page header with icon, title, subtitle and action buttons", QSize(720, 64),
           QList<PropDef>() << P("title", "string", QStringLiteral("My App")) << P("subtitle", "string", QString())
                            << P("icon", "icon", QStringLiteral("layout-dashboard"))
                            << P("actions", "list", QStringList() << "|refresh-cw" << "New|plus", "Properties", "Buttons on the right: Text|icon (either may be empty)")
                            << E("barStyle", QStringList() << "gradient" << "filled" << "light", "gradient")
                            << P("radius", "int", 0) << P("accent", "color", QStringLiteral("#1E3A8A")),
           QStringList() << "clicked" << "action")
      << T("TabBar", "Tab Bar", nav, "⊟", "Tabs, pills or a segmented control; switch views, forms or filters", QSize(320, 36),
           QList<PropDef>() << P("items", "list", QStringList() << "Overview" << "Orders" << "Customers") << P("current", "int", 0)
                            << E("tabStyle", QStringList() << "underline" << "pills" << "segmented", "underline")
                            << P("accent", "color", QStringLiteral("#2F6BED")) << items,
           QStringList() << "changed")
      << T("Steps", "Steps", nav, "①", "Progress through steps (wizard, order status): done, current and next", QSize(420, 60),
           QList<PropDef>() << P("items", "list", QStringList() << "Cart" << "Details" << "Payment" << "Done") << P("current", "int", 1)
                            << P("clickable", "bool", true) << E("orientation", QStringList() << "horizontal" << "vertical", "horizontal")
                            << P("accent", "color", QStringLiteral("#2F6BED")),
           QStringList() << "changed")
      << T("Breadcrumb", "Breadcrumb", nav, "›", "Path such as Home > Sales > 2024; parts can be clicked", QSize(280, 24),
           QList<PropDef>() << P("items", "list", QStringList() << "Home" << "Sales" << "2024")
                            << E("separator", QStringList() << "chevron" << "slash" << "dot", "chevron")
                            << P("accent", "color", QStringLiteral("#2F6BED")),
           QStringList() << "clicked")
      << T("Accordion", "Accordion", nav, "≡", "Collapsible sections; each item is Title|Text", QSize(320, 200),
           QList<PropDef>() << P("items", "list", QStringList() << "What is this?|A section that opens when clicked." << "Shipping|Orders ship within 2 days." << "Returns|30 days, no questions asked.")
                            << P("open", "int", 0, "Properties", "Section open at start (-1 = none)") << P("allowMultiple", "bool", false)
                            << P("accent", "color", QStringLiteral("#2F6BED")),
           QStringList() << "changed")
      << T("Rating", "Rating", in, "★", "Stars (or hearts) the user clicks to rate; bindable to a column", QSize(150, 28),
           QList<PropDef>() << P("value", "double", 4.0) << P("maximum", "int", 5) << P("readOnly", "bool", false)
                            << P("allowHalf", "bool", false) << P("showValue", "bool", false)
                            << E("shape", QStringList() << "star" << "heart" << "thumbs-up" << "circle" << "flame", "star")
                            << P("accent", "color", QStringLiteral("#F59E0B")) << bindField(),
           QStringList() << "changed")
      << T("ColorPicker", "Color Picker", in, "◧", "Colour box that opens a colour chooser; value is #RRGGBB", QSize(150, 30),
           QList<PropDef>() << P("value", "string", QStringLiteral("#2F6BED")) << P("showName", "bool", true) << bindField(),
           QStringList() << "changed")
      << T("CardList", "Card List", data, "☷", "Modern list of rows with avatar or icon, title, subtitle and value; items or a query", QSize(320, 240),
           QList<PropDef>() << P("items", "list", QStringList() << "Alex Morgan|Sales lead, North|$12,400" << "Sam Lee|Account manager|$9,870" << "Kim Park|New customer|$4,150",
                                 "Properties", "Title|Subtitle|Value|icon")
                            << E("leading", QStringList() << "avatar" << "icon" << "number" << "none", "avatar")
                            << P("rowHeight", "int", 60) << P("prefix", "string", QString(), "Properties", "Put before numeric values, e.g. $")
                            << P("accent", "color", QStringLiteral("#2F6BED"))
                            << P("bindQuery", "sql", QString(), "Data binding", "Query returning title, subtitle, value [, icon]"),
           QStringList() << "selected");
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
                              << E("action", QStringList() << "none" << "refresh" << "report" << "showForm" << "closeForm" << "back" << "forward" << "exportAll" << "runMacro" << "rebuildSheets" << "signOut" << "changePassword" << "quit", "none",
                                   "Properties", "Built-in action run before the clicked event. showForm turns to a page or opens a window or dialog; closeForm closes this dialog after the clicked event; back and forward go through the pages seen so far")
                              << P("actionArg", "string", QString(), "Properties", "Form name for showForm; the result for closeForm, e.g. ok (empty = cancel); macro (Sub) name for runMacro")
                              << E("variant", QStringList() << "default" << "primary" << "secondary" << "outline" << "text" << "success" << "danger" << "warning", "default",
                                   "Properties", "Modern look: primary = filled accent, secondary = soft tint, outline, text (link-like)")
                              << P("icon", "icon", QString(), "Properties", "Icon shown before the text (e.g. plus, save, trash, download)")
                              << P("radius", "int", 8, "Properties", "Corner roundness in pixels (for the modern variants)")
                              << P("accent", "color", QString(), "Properties", "Colour of the primary / secondary / outline variants (empty = blue)"),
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
                              << P("columnSettings", "text", QString(), "Columns", "Press ... to edit: titles, number formats, cell types, totals, drop-down lists, validation, calculated columns. One line per column: Amount | title=Total | format=$#,##0.00 | total=sum")
                              << P("conditionalFormats", "text", QString(), "Columns", "One rule per line: Amount > 1000 : green bold  /  Amount : bar blue  /  Amount : scale red yellow green  /  Status = Late : red row")
                              << P("sort", "string", QString(), "Columns", "Order at start, e.g. Amount desc, Name")
                              << P("frozenColumns", "int", 0, "Columns", "Columns that stay in view when scrolling sideways")
                              << P("editable", "bool", true) << P("allowAdd", "bool", true, "Properties", "Users may add rows (Ctrl++, paste below the last row)")
                              << P("allowDelete", "bool", true, "Properties", "Users may delete rows (Ctrl+-)")
                              << P("allowCustomize", "bool", true, "Properties", "Users may change formats, highlights, hidden and frozen columns in the running app")
                              << P("rememberLayout", "bool", false, "Properties", "Keep the user's column order, widths, formats and sorting for the next start")
                              << P("sortable", "bool", true, "Properties", "Click a heading to sort, Shift+click to sort by several columns")
                              << P("filterButtons", "bool", true, "Properties", "Excel-like filter menu in every heading")
                              << P("showToolbar", "bool", false, "Properties", "Buttons above the table: add, delete, undo, redo, find, totals, export")
                              << P("showTotals", "bool", false, "Properties", "Totals row under the table (choose the function with total= in columnSettings or by clicking it)")
                              << P("showStatusBar", "bool", false, "Properties", "Row count, and sum / average / count of the selected cells")
                              << E("selectionMode", QStringList() << "cells" << "rows", "cells", "Properties", "cells = select ranges like in Excel, rows = whole rows")
                              << P("showId", "bool", false) << P("showRowNumbers", "bool", true) << P("showGridLines", "bool", true)
                              << P("alternatingRows", "bool", true) << P("rowHeight", "int", 24) << P("wrapText", "bool", false),
             QStringList() << "selected" << "edited" << "cellEdited" << "rowAdded" << "rowsDeleted" << "doubleClicked" << "filtered")
        << T("TableManager", "Table Manager", data, "▤", "Lets the app's users manage the tables: create, rename, copy and delete tables, add, rename and convert columns, "
             "import Excel files and edit the rows like in Excel", QSize(760, 420),
             QList<PropDef>() << P("tables", "string", QString(), "Data binding", "Comma-separated tables to show; empty = every table of the app")
                              << P("editable", "bool", true, "Properties", "Users may change, add and delete rows")
                              << P("allowStructure", "bool", true, "Properties", "Users may create, rename and delete tables and columns")
                              << P("allowImport", "bool", true, "Properties", "Show the Import button (Excel and CSV files)"),
             QStringList() << "selected" << "changed")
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
        << T("LoginPanel", "Login Panel", "Security", "🔒", "Sign-in card: user name, hidden password and Sign in. With \"Require sign-in\" "
             "(Project settings) the app shows only this form until someone signs in. Passwords are stored as salted PBKDF2 hashes.", QSize(380, 430),
             QList<PropDef>() << P("title", "string", QStringLiteral("Sign in"))
                              << P("subtitle", "string", QStringLiteral("Welcome back. Sign in to continue."))
                              << P("buttonText", "string", QStringLiteral("Sign in"))
                              << P("userLabel", "string", QStringLiteral("User name"))
                              << P("passwordLabel", "string", QStringLiteral("Password"))
                              << P("icon", "icon", QStringLiteral("lock"))
                              << P("accent", "color", QStringLiteral("#2F6BED"))
                              << P("rememberUser", "bool", true, "Properties", "Fill in the last user name (never the password)")
                              << P("showPasswordToggle", "bool", true, "Properties", "An eye button that shows the password while held down")
#ifndef SGAB_NO_LLM
                              << P("faceSignIn", "bool", false, "Properties", "A Face button: people who set it up sign in by looking into the webcam (offline). "
                                   "New accounts are offered to set it up")
                              << P("fingerprintSignIn", "bool", false, "Properties", "A Fingerprint button: people who set it up sign in with the fingerprint reader "
                                   "(Windows Hello, Windows 10 or newer)")
#endif
             , QStringList() << "login" << "failed")
        << T("UserManager", "User Manager", "Security", "👥", "Administrators add users, reset passwords, change roles, disable or unlock accounts "
             "and see the sign-in history", QSize(640, 340),
             QList<PropDef>() << P("title", "string", QStringLiteral("Users"))
                              << P("roles", "list", QStringList() << "admin" << "user" << "viewer", "Properties", "Roles offered when adding a user")
                              << P("showHistory", "bool", true, "Properties", "Show the Sign-in history tab"),
             QStringList() << "changed")
        << T("UserMenu", "User Menu", "Security", "◉", "Who is signed in (initials, name, role) with Change password, Face and fingerprint (when the Login Panel offers them) and Sign out", QSize(300, 46),
             QList<PropDef>() << P("showRole", "bool", true) << P("showChangePassword", "bool", true)
                              << P("accent", "color", QStringLiteral("#2F6BED"), "Properties", "Colour of the initials circle"),
             QStringList() << "signedOut")
        << T("KpiCard", "KPI Card", data, "★", "Big number card (total, count, average...)", QSize(180, 90),
             QList<PropDef>() << P("title", "string", QStringLiteral("Total")) << P("value", "string", QStringLiteral("0"))
                              << P("bindQuery", "sql", QString(), "Data binding", "SQL returning one value")
                              << P("prefix", "string", QString()) << P("suffix", "string", QString()) << P("decimals", "int", 0)
                              << P("accent", "color", QStringLiteral("#2E86DE")),
             QStringList() << "clicked")
        << T("SearchBox", "Search Box", data, "⌕", "Live filter for a Data Grid", QSize(200, 28),
             QList<PropDef>() << P("placeholder", "string", QStringLiteral("Search..."))
                              << P("rounded", "bool", true, "Properties", "Pill-shaped box with a search icon")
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
        << T("Spreadsheet", "Spreadsheet (Excel)", excel, "⊞", "Shows Excel workbooks directly: every tab of one or many .xlsx/.csv files, live formulas, formats, merged cells, editable, savable", QSize(520, 280),
             QList<PropDef>() << P("filePath", "files", QString(), "Properties", "One or more .xlsx/.xlsm/.csv files separated by ; (relative paths are next to the project)")
                              << P("sheet", "string", QString(), "Properties", "Comma-separated sheet names to show; empty = every tab")
                              << P("editable", "bool", true) << P("showTabs", "bool", true)
                              << P("showFormulaBar", "bool", true, "Properties", "Cell name and formula above the sheet")
                              << P("showToolbar", "bool", false, "Properties", "Bold, colours, number formats, sums, rows and columns, save")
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
        << T("QrScanner", "QR Scanner", in, "⛶", "Reads QR codes, black and white or coloured, from the webcam or a picture and puts the text into a field, a table or a script. "
             "Several codes one after another, offline", QSize(300, 300),
             QList<PropDef>()
#ifndef SGAB_NO_LLM
                              << P("allowCamera", "bool", true, "Properties", "A button that starts the webcam")
                              << P("autoStart", "bool", false, "Properties", "Start the webcam when the form is shown")
                              << P("keepScanning", "bool", true, "Properties", "Go on after a code; off = the webcam stops at the first one")
#endif
                              << P("allowPictures", "bool", true, "Properties", "A button that opens a picture; pictures can also be dropped or pasted")
                              << P("beep", "bool", true, "Properties", "A sound for every code")
                              << P("showResult", "bool", true, "Properties", "Show the text of the last code")
                              << P("placeholder", "string", QStringLiteral("Point the camera at a QR code, or open a picture of one."))
                              << P("accent", "color", QStringLiteral("#2F6BED"))
                              << P("target", "widget", QString(), "Data binding", "The text goes into this widget; in a Data Grid the row with it is selected")
                              << bindField(),
             QStringList() << "scanned" << "failed")
        << T("DateTimeEdit", "Date-Time Picker", in, "▦◷", "Date and time input", QSize(170, 28),
             QList<PropDef>() << P("value", "string", QString()) << P("format", "string", QStringLiteral("yyyy-MM-dd HH:mm")) << bindField(),
             QStringList() << "changed")
        << T("ToggleSwitch", "Toggle Switch", in, "◐●", "On/off switch", QSize(140, 26),
             QList<PropDef>() << P("text", "string", QStringLiteral("On")) << P("checked", "bool", false)
                              << P("accent", "color", QStringLiteral("#2F6BED"), "Properties", "Colour of the switch when on") << bindField(),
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
    m_types << modernTypes();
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

QString WidgetRegistry::iconName(const QString &type)
{
    static const char *map[][2] = {
        {"Label", "type"}, {"Button", "rectangle-horizontal"}, {"LineEdit", "text-cursor-input"}, {"TextEdit", "notebook-pen"},
        {"SpinBox", "hash"}, {"DoubleSpinBox", "percent"}, {"CheckBox", "square-check"}, {"RadioButton", "circle-dot"},
        {"ComboBox", "chevrons-up-down"}, {"ListBox", "list"}, {"DateEdit", "calendar-days"}, {"Calendar", "calendar"},
        {"Slider", "sliders-horizontal"}, {"ProgressBar", "loader"}, {"GroupBox", "frame"}, {"Panel", "square-dashed-mouse-pointer"},
        {"Line", "minus"}, {"Image", "image"}, {"DataGrid", "table"}, {"TableManager", "table-properties"}, {"RecordNavigator", "arrow-left-right"},
        {"Chart", "chart-column"}, {"KpiCard", "trending-up"}, {"SearchBox", "search"}, {"ExcelImport", "file-down"},
        {"ExcelExport", "file-up"}, {"ReportButton", "file-text"}, {"ReportView", "book-open"}, {"Console", "square-terminal"},
        {"Timer", "timer"}, {"Spreadsheet", "sheet"}, {"PivotTable", "table-2"}, {"TreeView", "list-tree"},
        {"Gauge", "gauge"}, {"LcdNumber", "binary"}, {"Dial", "circle-dashed"}, {"TimeEdit", "clock"},
        {"DateTimeEdit", "calendar-clock"}, {"ToggleSwitch", "toggle-right"}, {"FilePicker", "folder-open"}, {"Hyperlink", "link"},
        {"Tags", "tags"}, {"Badge", "badge-check"}, {"Avatar", "circle-user"}, {"Icon", "sparkle"}, {"Alert", "circle-exclamation-point"},
        {"ProgressRing", "loader-circle"}, {"Spinner", "refresh-cw"}, {"Timeline", "milestone"}, {"Card", "id-card"},
        {"AppBar", "panels-top-left"}, {"TabBar", "folders"}, {"Steps", "list-checks"}, {"Breadcrumb", "chevrons-right"},
        {"Accordion", "rows-3"}, {"Rating", "star"}, {"ColorPicker", "palette"}, {"CardList", "layout-list"}, {"QrCode", "qr-code"}, {"QrScanner", "scan"},
        {"AiAssistant", "sparkles"}, {"LoginPanel", "lock"}, {"UserManager", "users"}, {"UserMenu", "circle-user"}, {0, 0}};
    for (int i = 0; map[i][0]; ++i) if (type == QLatin1String(map[i][0])) return QLatin1String(map[i][1]);
    return QString();
}

QColor WidgetRegistry::categoryColor(const QString &category)
{
    if (category == QLatin1String("Data")) return QColor(0x2F, 0x6B, 0xED);
    if (category.startsWith(QLatin1String("Excel"))) return QColor(0x16, 0x8A, 0x4A);
    if (category == QLatin1String("Input")) return QColor(0x7C, 0x3A, 0xED);
    if (category == QLatin1String("Layout")) return QColor(0x47, 0x55, 0x69);
    if (category == QLatin1String("Display")) return QColor(0xDB, 0x27, 0x77);
    if (category == QLatin1String("Navigation")) return QColor(0x08, 0x91, 0xB2);
    if (category.startsWith(QLatin1String("AI"))) return QColor(0x8B, 0x5C, 0xF6);
    if (category == QLatin1String("Security")) return QColor(0x0F, 0x76, 0x6E);
    return QColor(0xD9, 0x5D, 0x0F);
}

QIcon WidgetRegistry::icon(const WidgetType &t)
{
    QColor c = categoryColor(t.category);
    const QString n = iconName(t.id);
    if (!n.isEmpty() && IconSet::has(n)) return IconSet::tileIcon(n, c);
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QColor bg = c;
    bg.setAlphaF(0.14);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(1, 1, 30, 30), 8, 8);
    p.setPen(c);
    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(t.glyph.size() > 2 ? 10 : 15);
    p.setFont(f);
    p.drawText(QRect(0, 0, 32, 32), Qt::AlignCenter, t.glyph);
    return QIcon(pm);
}
